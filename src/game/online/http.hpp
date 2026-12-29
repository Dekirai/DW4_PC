#pragma once

// The online client's HTTPS transport (docs/SEAMLESS.md 10): one worker
// thread with a queue. Requests are synchronous on that thread, the game loop
// only submits and polls, so it never blocks on the network. The exchange
// itself is the platform's: WinHTTP on Windows; on Android the app's
// javax.net.ssl through JNI (set_https_backend below, platform_android.cpp
// and android/.../OnlineHttps.java, docs/ANDROID.md "The online transport").
//
// Pinning (the IP phase): the server's certificate is self-signed, so the
// system's root store does not vouch for it. Each request ignores an unknown
// CA and a name mismatch (never an expired certificate), and after the TLS
// handshake, before any byte of the request
// (token, password) leaves the machine, the SHA-256 of the leaf certificate's
// SubjectPublicKeyInfo is compared with the pins (WinHTTP: the SENDING_REQUEST
// callback, which closes the request on a mismatch, WinHTTP error 12017 for
// the caller; Android: the TrustManager, which fails the handshake); a
// mismatch sends nothing. Without pins in a pinned build every request fails
// closed. The domain phase (pinned == false) validates the chain and the name
// normally. Both platforms: TLS 1.2 or 1.3 only, the system's proxy, the
// timeouts kHttpConnectTimeoutMs / kHttpTransferTimeoutMs (WinHTTP's resolve,
// connect, send and receive limits; Android's HttpURLConnection has connect
// and read limits only, so OnlineHttps.java watches the name lookup with the
// connect and the sending of the body), an answer cut at kHttpBodyLimit.
#include "server_config.hpp"

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace dw4::game::online {

// Whether the platform has an HTTPS transport of its own: WinHTTP on Windows.
// Elsewhere only a registered backend (set_https_backend: the Android app's)
// carries requests; without one every request ends at once with "no HTTPS
// transport on this platform". https_transport() is the answer at run time.
#ifdef _WIN32
inline constexpr bool kHttpsTransport = true;
#else
inline constexpr bool kHttpsTransport = false;
#endif

// The transport's limits (both platforms): name resolution and connect,
// sending and each wait for answer bytes, and the answer's size (answers are
// small; a runaway body stops there).
inline constexpr int kHttpConnectTimeoutMs = 5000;
inline constexpr int kHttpTransferTimeoutMs = 15000;
inline constexpr int kHttpNoticeTimeoutMs = 500; // per phase, best-effort notices only
inline constexpr std::size_t kHttpBodyLimit = std::size_t(8) << 20;

struct HttpRequest {
    std::string method = "GET";
    std::string path;                 // below the endpoint's base path, e.g. "/rooms"
    std::string body;
    std::string content_type;         // "application/json" when body is JSON
    std::vector<std::pair<std::string, std::string>> headers;
    bool authorized = true;           // sends the bearer token when one is set
    bool best_effort = false;         // short deadlines, no redirects or response body
};

struct HttpResponse {
    int status = 0;                   // 0: no answer (see error)
    std::string body;
    std::string error;                // transport error text
    bool pin_mismatch = false;        // the server's key matched no pin: nothing was sent
    std::string server_pin;           // the key the server showed (diagnostics)
    bool ok() const { return status >= 200 && status < 300; }
};

// The base64 SHA-256 SPKI pin of a DER certificate (the same value as
// "DW4Online.Server tls-pin"); empty on malformed input (and on a platform
// without CryptoAPI: Android computes its pins in OnlineHttps.java).
std::string spki_pin_of_certificate(const std::vector<std::uint8_t>& der);

// One exchange as a platform backend gets it (built by the worker on its
// thread). The backend keeps the rules in the comment at the top: pinned ->
// the leaf's SPKI pin must be one of endpoint->pins, checked before any byte
// of the request is sent, a mismatch sets pin_mismatch and server_pin and
// sends nothing; the timeouts and the body limit above; TLS 1.2 or 1.3.
struct HttpsExchange {
    const ServerEndpoint* endpoint = nullptr;
    const HttpRequest* request = nullptr;
    std::string url;          // https://host:port/base/path ("[::1]" bracketed)
    std::string token;        // the bearer token to send (request->authorized), or ""
    std::string user_agent;
};
using HttpsBackend = HttpResponse (*)(const HttpsExchange& exchange);

// The platform's backend, set by the app at start (Android: the JNI
// transport; tests: a fake) and used by every request from then on, also on
// Windows in place of WinHTTP (tests only); nullptr goes back to the
// platform's own transport.
void set_https_backend(HttpsBackend backend);
// Whether requests can reach a server here: the platform's own transport
// (kHttpsTransport) or a registered backend.
bool https_transport();
// "https://host:port" + base_path + path for an endpoint (an IPv6 host in
// brackets): the URL a backend opens.
std::string request_url(const ServerEndpoint& endpoint, const std::string& path);

class HttpWorker {
public:
    explicit HttpWorker(ServerEndpoint endpoint, std::string user_agent = "DW4_PC");
    ~HttpWorker();
    HttpWorker(const HttpWorker&) = delete;
    HttpWorker& operator=(const HttpWorker&) = delete;

    const ServerEndpoint& endpoint() const { return endpoint_; }
    void set_token(std::string token);
    // Queues a request; the id comes back with its response.
    std::uint64_t submit(HttpRequest request);
    // A finished request, oldest first.
    std::optional<std::pair<std::uint64_t, HttpResponse>> poll();
    // Waits for one id (tools and tests; never the game loop).
    HttpResponse wait(std::uint64_t id);

private:
    void run();
    HttpResponse perform(const HttpRequest& request);
    HttpResponse perform_platform(const HttpRequest& request); // WinHTTP (Windows), else none

    ServerEndpoint endpoint_;
    std::string user_agent_;
    std::mutex mutex_;
    std::condition_variable wake_, done_wake_;
    std::deque<std::pair<std::uint64_t, HttpRequest>> queue_;
    std::deque<std::pair<std::uint64_t, HttpResponse>> done_;
    std::string token_;
    std::uint64_t next_id_ = 1;
    bool stop_ = false;
    void* session_ = nullptr;
    void* connect_ = nullptr;
    std::thread thread_;
};

} // namespace dw4::game::online
