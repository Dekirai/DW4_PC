#include "website.hpp"

#include <utility>

namespace dw4::game::online {
namespace {

UrlOpener& opener() {
    static UrlOpener value;
    return value;
}

std::string& note() {
    static std::string value;
    return value;
}

} // namespace

std::string site_base(const ServerEndpoint& endpoint) {

#ifdef DW4_LOCAL_TEST_ONLY
    if (endpoint.development && endpoint.host == "127.0.0.1" && endpoint.port == 39761) return public_website();
#endif
    std::string text = "https://" + endpoint.host;
    if (endpoint.port != 443) text += ":" + std::to_string(endpoint.port);
    std::string path = endpoint.base_path;
    constexpr std::string_view api = "/api/v1";
    if (path.size() >= api.size() && std::string_view(path).substr(path.size() - api.size()) == api) path.resize(path.size() - api.size());
    while (!path.empty() && path.back() == '/') path.pop_back();
    return text + path;
}

std::string percent_encode(std::string_view text) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    for (const char c : text) {
        const auto b = static_cast<unsigned char>(c);
        if ((b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z') || (b >= '0' && b <= '9') || b == '-' || b == '.' || b == '_' || b == '~') {
            out += char(b);
        } else {
            out += '%';
            out += kHex[b >> 4];
            out += kHex[b & 15];
        }
    }
    return out;
}

std::string page_url(std::string_view site, WebPage page, std::string_view name, int box) {
    std::string base(site);
    if (page == WebPage::profile) return base + "/u/" + percent_encode(name);
    if (page == WebPage::look) return base + "/account/look";
    if (page == WebPage::trade) return base + "/account/trade";
    if (page == WebPage::mail) return base + "/account/mail";
    if (page == WebPage::character) return base + "/account#box" + std::to_string(box);
    return base + "/leaderboards";
}

std::string web_page_url(const ServerEndpoint& endpoint, WebPage page, std::string_view name) {
    return page_url(site_base(endpoint), page, name);
}

std::string website_for(const ServerEndpoint& endpoint) { return endpoint.development ? site_base(endpoint) : public_website(); }

void set_url_opener(UrlOpener value) { opener() = std::move(value); }

std::string open_website(WebPage page, std::string_view account, int box) {
    if (page == WebPage::profile && account.empty()) return note() = "Log in to open your profile.";
    const auto url = page_url(website_for(server_endpoint()), page, account, box);
    const bool opened = opener() && opener()(url);
    note() = opened ? "Opened in your browser: " + url : "The browser could not be opened. The address: " + url;
    return note();
}

const std::string& website_note() { return note(); }

} // namespace dw4::game::online
