#pragma once

// The website from the game (0.2.6, the website design's stage W9, its 7):
// F1 > Online (and the console menu's Online page) "Open my profile" and
// "Leaderboards" open {site}/u/{name} and {site}/leaderboards in the system
// browser (SDL_OpenURL; on Android SDL opens the browser app). The site is the
// configured server address (server_config.hpp) without the API's "/api/v1";
// the name is percent-encoded. No protocol change, nothing on the wire.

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
// {site}/u/{name} or {site}/leaderboards.
std::string web_page_url(const ServerEndpoint& endpoint, WebPage page, std::string_view name = {});

// Opens a URL in the system browser: the game sets SDL_OpenURL at its start;
// tests inject their own. Without one nothing opens (false).
using UrlOpener = std::function<bool(const std::string& url)>;
void set_url_opener(UrlOpener opener);

// Opens the page of the build's server (server_endpoint()) for `account`
// (the logged-in user name) and returns the line for the player (the address
// either way, so a refused open can be typed in by hand); website_note()
// keeps it for the menus.
std::string open_website(WebPage page, std::string_view account);
const std::string& website_note();

} // namespace dw4::game::online
