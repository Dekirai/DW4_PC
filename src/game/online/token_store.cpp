#include "token_store.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dpapi.h>
#endif

#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>

namespace dw4::game::online {

namespace {
constexpr char kMagic[8] = {'D', 'W', '4', 'T', 'O', 'K', 'E', 'N'};
std::string entropy_of(const std::string& server, const std::string& account) { return "dw4online|" + server + "|" + account; }

void put_u32(char* at, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) at[i] = char((value >> (8 * i)) & 0xFF);
}
std::uint32_t get_u32(const unsigned char* at) {
    return std::uint32_t(at[0]) | std::uint32_t(at[1]) << 8 | std::uint32_t(at[2]) << 16 | std::uint32_t(at[3]) << 24;
}

#ifdef _WIN32
std::optional<std::vector<unsigned char>> dpapi_protect(const std::string& secret, const std::string& entropy) {
    DATA_BLOB in{DWORD(secret.size()), reinterpret_cast<BYTE*>(const_cast<char*>(secret.data()))};
    DATA_BLOB extra{DWORD(entropy.size()), reinterpret_cast<BYTE*>(const_cast<char*>(entropy.data()))};
    DATA_BLOB out{};
    if (!CryptProtectData(&in, L"DW4_PC online token", &extra, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return std::nullopt;
    std::vector<unsigned char> blob(out.pbData, out.pbData + out.cbData);
    LocalFree(out.pbData);
    return blob;
}

std::optional<std::string> dpapi_unprotect(const std::vector<unsigned char>& blob, const std::string& entropy) {
    DATA_BLOB in{DWORD(blob.size()), const_cast<BYTE*>(blob.data())};
    DATA_BLOB extra{DWORD(entropy.size()), reinterpret_cast<BYTE*>(const_cast<char*>(entropy.data()))};
    DATA_BLOB out{};
    if (!CryptUnprotectData(&in, nullptr, &extra, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return std::nullopt;
    std::string secret(reinterpret_cast<const char*>(out.pbData), out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return secret;
}
#endif

std::mutex g_mutex;
TokenProtector g_protector = platform_token_protector();

TokenProtector current() {
    std::lock_guard lock(g_mutex);
    return g_protector;
}
} // namespace

TokenProtector platform_token_protector() {
    TokenProtector p;
#ifdef _WIN32
    p.format = kTokenFormatDpapi;
    p.protect = dpapi_protect;
    p.unprotect = dpapi_unprotect;
#endif
    return p;
}

void set_token_protector(const TokenProtector& protector) {
    std::lock_guard lock(g_mutex);
    g_protector = protector;
}

bool tokens_remembered() {
    const auto p = current();
    return p.protect && p.unprotect;
}

std::optional<std::vector<unsigned char>> protect(const std::string& secret, const std::string& entropy) {
    const auto p = current();
    if (!p.protect || !p.unprotect) return std::nullopt;
    return p.protect(secret, entropy);
}

std::optional<std::string> unprotect(const std::vector<unsigned char>& blob, const std::string& entropy) {
    const auto p = current();
    if (!p.protect || !p.unprotect) return std::nullopt;
    return p.unprotect(blob, entropy);
}

std::filesystem::path token_file(const std::filesystem::path& folder, const std::string& account) {
    std::string name;
    for (const char c : account) name += (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ? c : '_';
    if (name.empty()) name = "_";
    return folder / (name + ".token");
}

bool save_token(const std::filesystem::path& folder, const std::string& server, const std::string& account, const std::string& token) {
    const auto p = current();
    if (!p.protect || !p.unprotect) return false;
    const auto blob = p.protect(token, entropy_of(server, account));
    if (!blob || blob->empty() || blob->size() > 65536 - 16) return false;
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    const auto path = token_file(folder, account);
    const auto temp = path.string() + ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        char header[16];
        std::memcpy(header, kMagic, 8);
        put_u32(header + 8, p.format);
        put_u32(header + 12, std::uint32_t(blob->size()));
        out.write(header, 16);
        out.write(reinterpret_cast<const char*>(blob->data()), std::streamsize(blob->size()));
        if (!out) return false;
    }
    std::filesystem::rename(temp, path, error);
    return !error;
}

std::optional<std::string> load_token(const std::filesystem::path& folder, const std::string& server, const std::string& account) {
    const auto p = current();
    if (!p.protect || !p.unprotect) return std::nullopt;
    std::ifstream in(token_file(folder, account), std::ios::binary);
    if (!in) return std::nullopt;
    const std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    if (bytes.size() < 16 || bytes.size() > 65536 || std::memcmp(bytes.data(), kMagic, 8) != 0) return std::nullopt;
    const std::uint32_t format = get_u32(bytes.data() + 8), length = get_u32(bytes.data() + 12);
    if (format != p.format || length != bytes.size() - 16) return std::nullopt;
    return p.unprotect(std::vector<unsigned char>(bytes.begin() + 16, bytes.end()), entropy_of(server, account));
}

void forget_token(const std::filesystem::path& folder, const std::string& account) {
    std::error_code error;
    std::filesystem::remove(token_file(folder, account), error);
}

} // namespace dw4::game::online
