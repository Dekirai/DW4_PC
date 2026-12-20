#pragma once

// The website from the game (0.2.6, the website design's stage W9, its 7):
// F1 > Online (and the console menu's Online page) "Open my profile",
// "Leaderboards" and "Player trade" open {site}/u/{name}, {site}/leaderboards
// and {site}/account/trade in the system browser (SDL_OpenURL; on Android SDL
// opens the browser app). The site is the public website (server_config.hpp
// public_website()); a development build pointed at a local test server opens
// that server's own address without the API's "/api/v1" instead. The name is
// percent-encoded. No protocol change, nothing on the wire.

#include "server_config.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace dw4::game::online {

// "https://host[:port]" and the endpoint's base path without its last
// "/api/v1" (a base path without it stays whole); no trailing slash.
std::string site_base(const ServerEndpoint& endpoint);
// RFC 3986: the unreserved characters (A-Z a-z 0-9 - . _ ~) stay, every
// other byte of the UTF-8 text becomes %XX (upper-case hex).
std::string percent_encode(std::string_view text);

enum class WebPage : std::uint8_t { profile, leaderboards, trade };
// {site}/u/{name}, {site}/leaderboards or {site}/account/trade for a site without a trailing slash.
std::string page_url(std::string_view site, WebPage page, std::string_view name = {});
// page_url on site_base(endpoint).
std::string web_page_url(const ServerEndpoint& endpoint, WebPage page, std::string_view name = {});
// The site the buttons open for the build's endpoint: a development (loopback)
// endpoint's own site_base, else public_website().
std::string website_for(const ServerEndpoint& endpoint);

// Opens a URL in the system browser: the game sets SDL_OpenURL at its start;
// tests inject their own. Without one nothing opens (false).
using UrlOpener = std::function<bool(const std::string& url)>;
void set_url_opener(UrlOpener opener);

// Opens the page of website_for(server_endpoint()) for `account`
// (the logged-in user name) and returns the line for the player (the address
// either way, so a refused open can be typed in by hand); website_note()
// keeps it for the menus.
std::string open_website(WebPage page, std::string_view account);
const std::string& website_note();

} // namespace dw4::game::online
