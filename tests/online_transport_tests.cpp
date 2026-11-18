// The platform transport's shared rules (online/http.hpp, online/token_store.hpp)
// without a network: what HttpWorker hands a platform backend (the Android
// app's JNI transport, docs/ANDROID.md "The online transport") and what it
// makes of the answer (fail closed without pins, a pin mismatch never counts
// as an answer, the body limit), the request URL, and the token file with a
// platform protector of another format (the Android Keystore's: format 2).
#include "online/api.hpp"
#include "online/http.hpp"
#include "online/server_config.hpp"
#include "online/token_store.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace {
using namespace dw4::game::online;
int checks{};
void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

// The fake backend: what it was asked and what it answers.
struct Seen {
    std::mutex mutex;
    int calls = 0;
    std::string url, token, user_agent, method, body, content_type;
    std::vector<std::string> pins;
    bool pinned = false;
    std::vector<std::pair<std::string, std::string>> headers;
};
Seen g_seen;
HttpResponse g_answer;

HttpResponse fake_backend(const HttpsExchange& x) {
    std::lock_guard lock(g_seen.mutex);
    ++g_seen.calls;
    g_seen.url = x.url;
    g_seen.token = x.token;
    g_seen.user_agent = x.user_agent;
    g_seen.method = x.request->method;
    g_seen.body = x.request->body;
    g_seen.content_type = x.request->content_type;
    g_seen.headers = x.request->headers;
    g_seen.pins = x.endpoint->pins;
    g_seen.pinned = x.endpoint->pinned;
    return g_answer;
}

int calls() {
    std::lock_guard lock(g_seen.mutex);
    return g_seen.calls;
}

ServerEndpoint test_endpoint() {
    ServerEndpoint e;
    e.host = "127.0.0.1";
    e.port = 61150;
    e.base_path = "/api/v1";
    e.pinned = true;
    e.pins = {"AAAA", "BBBB"};
    return e;
}

void urls() {
    auto e = test_endpoint();
    check(request_url(e, "/status") == "https://127.0.0.1:61150/api/v1/status", "an IPv4 host with its port and base path");
    e.host = "::1";
    check(request_url(e, "/me") == "https://[::1]:61150/api/v1/me", "an IPv6 host in brackets");
    e = release_endpoint();
    check(request_url(e, "/status").rfind("https://" + e.host + ":" + std::to_string(e.port) + e.base_path, 0) == 0, "the release endpoint");
}

void backend_contract() {
    const bool platform = https_transport();
    check(platform == kHttpsTransport, "without a backend: the platform's own transport only");
    set_https_backend(fake_backend);
    check(https_transport(), "a registered backend is a transport");
    {
        HttpWorker worker(test_endpoint(), "DW4_PC/test");
        worker.set_token("secret-token");
        g_answer = HttpResponse{};
        g_answer.status = 200;
        g_answer.body = R"({"version":"0.2.1"})";
        auto status = worker.wait(worker.submit(api::status_request()));
        check(status.status == 200 && status.body == g_answer.body && status.error.empty(), "the backend's answer comes back");
        {
            std::lock_guard lock(g_seen.mutex);
            check(g_seen.url == "https://127.0.0.1:61150/api/v1/status" && g_seen.method == "GET", "the URL and the method");
            check(g_seen.token.empty(), "an unauthorized request (the status) carries no token");
            check(g_seen.user_agent == "DW4_PC/test", "the user agent");
            check(g_seen.pinned && g_seen.pins == std::vector<std::string>{"AAAA", "BBBB"}, "the pins go with the exchange");
        }
        HttpRequest put;
        put.method = "PUT";
        put.path = "/cloud-save";
        put.body = std::string("\x00\x01\x02", 3);
        put.content_type = "application/octet-stream";
        put.headers = {{"If-None-Match", "*"}, {"X-Sha256", "ab"}};
        auto stored = worker.wait(worker.submit(put));
        check(stored.ok(), "an authorized request");
        {
            std::lock_guard lock(g_seen.mutex);
            check(g_seen.token == "secret-token", "an authorized request carries the token");
            check(g_seen.body == put.body && g_seen.content_type == put.content_type && g_seen.headers == put.headers,
                  "the body (binary), its type and the headers");
        }
        // A pin mismatch: nothing counts as an answer, the key the server showed stays.
        g_answer = HttpResponse{};
        g_answer.status = 200;
        g_answer.body = "leak";
        g_answer.pin_mismatch = true;
        g_answer.server_pin = "CCCC";
        auto refused = worker.wait(worker.submit(api::status_request()));
        check(refused.status == 0 && refused.body.empty() && !refused.ok(), "a pin mismatch is no answer");
        check(refused.pin_mismatch && refused.server_pin == "CCCC", "the mismatch and the key the server showed");
        check(refused.error.find("not the pinned one") != std::string::npos, "the mismatch's text");
        // No answer without a reason gets one.
        g_answer = HttpResponse{};
        auto silent = worker.wait(worker.submit(api::status_request()));
        check(silent.status == 0 && !silent.error.empty(), "no answer: a reason");
        check(api::problem_text(silent) == silent.error, "the screens show the transport's reason");
        // A runaway body is cut at the limit.
        g_answer = HttpResponse{};
        g_answer.status = 200;
        g_answer.body.assign(kHttpBodyLimit + 1000, 'x');
        auto big = worker.wait(worker.submit(api::status_request()));
        check(big.body.size() == kHttpBodyLimit, "the body limit");
    }
    {
        // A pinned endpoint without pins fails closed before the backend opens anything.
        auto e = test_endpoint();
        e.pins.clear();
        HttpWorker worker(e);
        const int before = calls();
        const auto response = worker.wait(worker.submit(api::status_request()));
        check(response.status == 0 && response.error.find("no pin") != std::string::npos, "fail closed without pins");
        check(calls() == before, "the backend never saw it");
    }
    {
        // The domain phase: unpinned, no pins needed.
        auto e = test_endpoint();
        e.pinned = false;
        e.pins.clear();
        HttpWorker worker(e);
        g_answer = HttpResponse{};
        g_answer.status = 204;
        check(worker.wait(worker.submit(api::status_request())).status == 204, "unpinned: the chain is the backend's to check");
        std::lock_guard lock(g_seen.mutex);
        check(!g_seen.pinned && g_seen.pins.empty(), "unpinned: no pins passed");
    }
    check(kHttpConnectTimeoutMs == 5000 && kHttpTransferTimeoutMs == 15000 && kHttpBodyLimit == (8u << 20), "the limits both platforms keep");
    set_https_backend(nullptr);
    check(https_transport() == platform, "the platform's own transport again");
}

// A stand-in for the Android Keystore's protection (format 2): the secret
// XOR a byte, the entropy kept in front (it must match to open).
std::optional<std::vector<unsigned char>> fake_protect(const std::string& secret, const std::string& entropy) {
    std::vector<unsigned char> blob(entropy.begin(), entropy.end());
    blob.push_back(0);
    for (const char c : secret) blob.push_back((unsigned char)(c ^ 0x5a));
    return blob;
}
std::optional<std::string> fake_unprotect(const std::vector<unsigned char>& blob, const std::string& entropy) {
    if (blob.size() <= entropy.size() || std::string(blob.begin(), blob.begin() + std::ptrdiff_t(entropy.size())) != entropy ||
        blob[entropy.size()] != 0)
        return std::nullopt;
    std::string secret;
    for (std::size_t i = entropy.size() + 1; i < blob.size(); ++i) secret.push_back(char(blob[i] ^ 0x5a));
    return secret;
}

std::filesystem::path temp_folder(const char* name) {
#ifdef _WIN32
    const auto pid = GetCurrentProcessId();
#else
    const auto pid = getpid();
#endif
    return std::filesystem::temp_directory_path() / (std::string(name) + std::to_string(pid));
}

std::string file_bytes(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void tokens() {
    const auto folder = temp_folder("dw4_online_transport_");
    std::filesystem::remove_all(folder);
    const auto platform = platform_token_protector();
#ifdef _WIN32
    check(platform.format == kTokenFormatDpapi && tokens_remembered(), "Windows: DPAPI, format 1");
    check(save_token(folder, "127.0.0.1:61150", "kim", "dpapi-token"), "a DPAPI token");
#else
    check(!tokens_remembered(), "no platform protector: nothing remembered");
#endif
    TokenProtector keystore;
    keystore.format = kTokenFormatAndroidKeystore;
    keystore.protect = fake_protect;
    keystore.unprotect = fake_unprotect;
    set_token_protector(keystore);
    check(tokens_remembered(), "a protector with both calls remembers");
    check(!load_token(folder, "127.0.0.1:61150", "kim"), "another platform's format is not read");
    check(save_token(folder, "127.0.0.1:61150", "lee", "keystore-token"), "saved with format 2");
    const std::string bytes = file_bytes(token_file(folder, "lee"));
    check(bytes.size() > 16 && bytes.rfind("DW4TOKEN", 0) == 0, "the file's magic");
    check(bytes[8] == 2 && bytes[9] == 0 && bytes[10] == 0 && bytes[11] == 0, "format 2, little endian");
    const std::uint32_t length = std::uint32_t((unsigned char)bytes[12]) | std::uint32_t((unsigned char)bytes[13]) << 8 |
                                 std::uint32_t((unsigned char)bytes[14]) << 16 | std::uint32_t((unsigned char)bytes[15]) << 24;
    check(length == bytes.size() - 16, "the blob's length");
    check(bytes.find("keystore-token") == std::string::npos, "no plain token in the file");
    check(load_token(folder, "127.0.0.1:61150", "lee") == "keystore-token", "read back");
    check(!load_token(folder, "127.0.0.1:61151", "lee"), "another server does not open it");
    std::filesystem::copy_file(token_file(folder, "lee"), token_file(folder, "max"));
    check(!load_token(folder, "127.0.0.1:61150", "max"), "another account does not open it");
    {
        std::string damaged = bytes;
        damaged[12] = char(damaged[12] + 1);
        std::ofstream out(token_file(folder, "lee"), std::ios::binary | std::ios::trunc);
        out << damaged;
    }
    check(!load_token(folder, "127.0.0.1:61150", "lee"), "a wrong length is refused");
    set_token_protector(TokenProtector{});
    check(!tokens_remembered() && !save_token(folder, "127.0.0.1:61150", "lee", "x"), "no protector: nothing is remembered");
    check(!load_token(folder, "127.0.0.1:61150", "max"), "no protector: nothing is read");
    set_token_protector(platform);
#ifdef _WIN32
    check(load_token(folder, "127.0.0.1:61150", "kim") == "dpapi-token", "DPAPI again: its own file opens");
#endif
    std::filesystem::remove_all(folder);
}
} // namespace

int main() {
    try {
        urls();
        backend_contract();
        tokens();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << checks << " checks passed\n";
    return 0;
}
