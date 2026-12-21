// The website buttons of F1 > Online (0.2.6, the website design's stage W9): the URL builder (the site without the
// API path, the percent-encoded name) and the opener, injected here: a test never opens a browser.

#include "online/server_config.hpp"
#include "online/website.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace dw4::game::online;

namespace {

int checks = 0;

void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

ServerEndpoint endpoint(std::string host, int port, std::string base_path) {
    ServerEndpoint e;
    e.host = std::move(host);
    e.port = port;
    e.base_path = std::move(base_path);
    return e;
}

void site_and_pages() {
    const auto pinned = endpoint("192.0.2.7", 8443, "/api/v1");
    check(site_base(pinned) == "https://192.0.2.7:8443", "an address with a port: no /api/v1");
    const auto domain = endpoint("dw4.example", 443, "/dw4online/api/v1");
    check(site_base(domain) == "https://dw4.example/dw4online", "a path base keeps its prefix, the port 443 is left out");
    check(site_base(endpoint("dw4.example", 443, "/site/")) == "https://dw4.example/site", "a base path without /api/v1 stays (no slash at the end)");
    check(site_base(endpoint("dw4.example", 443, "")) == "https://dw4.example", "no base path");
    check(web_page_url(pinned, WebPage::profile, "Tamer_01") == "https://192.0.2.7:8443/u/Tamer_01", "the profile");
    check(web_page_url(domain, WebPage::leaderboards) == "https://dw4.example/dw4online/leaderboards", "the leaderboards");
    check(web_page_url(domain, WebPage::trade) == "https://dw4.example/dw4online/account/trade", "trading preserves the path base");
    check(web_page_url(domain, WebPage::profile, "a-b") == "https://dw4.example/dw4online/u/a-b", "a name of the server's shape stays as it is");
    const auto release = release_endpoint();
    check(web_page_url(release, WebPage::leaderboards).find("/api/") == std::string::npos &&
              web_page_url(release, WebPage::leaderboards).rfind("https://", 0) == 0,
          "the release site: https, no API path");
}

void encoding() {
    check(percent_encode("AZaz09-._~") == "AZaz09-._~", "unreserved characters stay");
    check(percent_encode("a b/c?d#e%f&g") == "a%20b%2Fc%3Fd%23e%25f%26g", "reserved characters are encoded");
    check(percent_encode("\xC3\xBC") == "%C3%BC", "UTF-8 bytes, upper-case hex");
    check(percent_encode("") == "", "nothing");
    check(web_page_url(endpoint("h", 443, "/api/v1"), WebPage::profile, "../admin") == "https://h/u/..%2Fadmin", "no path of its own");
}

void opener() {
    std::vector<std::string> opened;
    set_url_opener([&opened](const std::string& url) {
        opened.push_back(url);
        return true;
    });
    const auto line = open_website(WebPage::profile, "Kim");
    check(opened.size() == 1 && opened[0] == web_page_url(server_endpoint(), WebPage::profile, "Kim"), "the profile of the build's server");
    check(line == website_note() && line.find(opened[0]) != std::string::npos && line.rfind("Opened", 0) == 0, "the player's line names it");
    open_website(WebPage::leaderboards, "");
    check(opened.size() == 2 && opened[1] == web_page_url(server_endpoint(), WebPage::leaderboards), "the leaderboards need no login");
    check(open_website(WebPage::profile, "").find("Log in") == 0 && opened.size() == 2, "no profile without a name");
    set_url_opener([](const std::string&) { return false; });
    const auto refused = open_website(WebPage::leaderboards, "Kim");
    check(refused.find("could not be opened") != std::string::npos && refused.find("/leaderboards") != std::string::npos,
          "a refused open shows the address");
    set_url_opener(nullptr);
    check(open_website(WebPage::leaderboards, "Kim").find("could not be opened") != std::string::npos, "no opener: nothing opens");
}

} // namespace

int main() {
    try {
        site_and_pages();
        encoding();
        opener();
    } catch (const std::exception& e) {
        std::cerr << "FAIL after " << checks << " checks: " << e.what() << '\n';
        return 1;
    }
    std::cout << "online website: " << checks << " checks passed\n";
    return 0;
}
