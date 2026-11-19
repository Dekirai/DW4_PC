#include "lan_page.hpp"

#include <algorithm>

namespace dw4::game::lan {

namespace {

std::string_view trimmed(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r' || text.back() == '\n')) text.remove_suffix(1);
    return text;
}

bool digit(char c) { return c >= '0' && c <= '9'; }

// A dotted IPv4 address ("192.168.1.20": four numbers 0-255). No host
// names: their lookup (DNS, LLMNR, NetBIOS) could stop the game for seconds
// (the join runs in the game's loop); no leading zeros ("192.168.001.010"
// reads as octal in the system's parser: another address than the one meant).
bool host_ok(std::string_view host) {
    if (host.empty() || host.size() > 15) return false;
    int parts = 0;
    std::size_t at = 0;
    while (at <= host.size()) {
        const auto end = std::min(host.find('.', at), host.size());
        const auto part = host.substr(at, end - at);
        if (part.empty() || part.size() > 3 || !std::all_of(part.begin(), part.end(), digit) || (part.size() > 1 && part.front() == '0') ||
            std::stoi(std::string(part)) > 255)
            return false;
        ++parts;
        at = end + 1;
    }
    return parts == 4;
}

std::string join_text(const std::string& address, int port) { return port == kDefaultPort ? address : address + ":" + std::to_string(port); }

} // namespace

std::optional<int> parse_port(std::string_view text, std::string& error) {
    text = trimmed(text);
    if (text.empty() || text.size() > 5 || !std::all_of(text.begin(), text.end(), digit) || std::stoi(std::string(text)) < kMinPort ||
        std::stoi(std::string(text)) > kMaxPort) {
        error = "The port is a number from " + std::to_string(kMinPort) + " to " + std::to_string(kMaxPort) + ".";
        return std::nullopt;
    }
    return std::stoi(std::string(text));
}

std::optional<Target> parse_target(std::string_view text, std::string& error) {
    text = trimmed(text);
    if (text.empty()) {
        error = "Type the host's address first: its LAN page shows it (e.g. 192.168.1.20).";
        return std::nullopt;
    }
    const std::string bad = "\"" + std::string(text) + "\" is no address: type the host's address, e.g. 192.168.1.20 or 192.168.1.20:52040.";
    Target target;
    std::string_view host = text;
    const auto colon = text.find(':');
    if (colon != std::string_view::npos) {
        // (One colon: host:port; two or more, or brackets: an IPv6 address.)
        if (text.find(':', colon + 1) != std::string_view::npos || text.front() == '[') {
            error = "LAN games play over IPv4 only: type the host's IPv4 address, e.g. 192.168.1.20 (its LAN page shows it).";
            return std::nullopt;
        }
        host = text.substr(0, colon);
        const auto port = parse_port(text.substr(colon + 1), error);
        if (!port) return std::nullopt;
        target.port = *port;
    }
    if (!host_ok(host)) {
        error = bad;
        return std::nullopt;
    }
    target.host = std::string(host);
    return target;
}

std::string question_title(bool host) { return host ? "Host a LAN game?" : "Join a LAN game?"; }

std::string question_text() {
    return "When everyone is in, every machine starts at the title together: the game you are playing now ends then, and progress since your "
           "last save is lost. Save in the game first.";
}

std::string LanPage::lock(const Facts& facts) const {
    if (!facts.refusal.empty()) return facts.refusal;
    if (facts.online) return "Go offline first: online play and a LAN game do not run at the same time.";
    if (facts.overflow) return "Leave Data Overflow first.";
    if (facts.phase != Phase::idle) return "A LAN game is under way.";
    return {};
}

void LanPage::host(const Facts& facts) {
    if (const auto why = lock(facts); !why.empty()) {
        failed(why, false);
        return;
    }
    if (port < kMinPort || port > kMaxPort) {
        failed("The port is a number from " + std::to_string(kMinPort) + " to " + std::to_string(kMaxPort) + ".", false);
        return;
    }
    error_.clear();
    Request r;
    r.kind = Request::Kind::host;
    r.port = port;
    r.players = std::clamp(players, kMinPlayers, kMaxPlayers);
    request_ = r;
}

void LanPage::join(const Facts& facts) {
    if (const auto why = lock(facts); !why.empty()) {
        failed(why, true);
        return;
    }
    std::string why;
    const auto target = parse_target(address, why);
    // (The trace lines leave out what was typed: the host's address before
    // its port in the connect's texts, the quoted text when it is none.)
    typed_ = target ? target->host + ":" : "\"" + std::string(trimmed(address)) + "\"";
    if (!target) {
        failed(why, true);
        return;
    }
    error_.clear();
    Request r;
    r.kind = Request::Kind::join;
    r.target = *target;
    r.address = std::string(trimmed(address));
    request_ = r;
}

void LanPage::cancel() {
    Request r;
    r.kind = Request::Kind::cancel;
    request_ = r;
}

void LanPage::leave() {
    Request r;
    r.kind = Request::Kind::leave;
    request_ = r;
}

std::optional<Request> LanPage::take_request() {
    auto r = request_;
    request_.reset();
    return r;
}

std::vector<InfoLine> LanPage::lines(const Facts& facts) const {
    std::vector<InfoLine> out;
    switch (facts.phase) {
    case Phase::idle: {
        out.push_back({InfoTone::normal, kAbout});
        const std::string why = lock(facts);
        if (!why.empty()) out.push_back({InfoTone::warn, why});
        else if (facts.game_running) out.push_back({InfoTone::warn, kRunningNote});
        break;
    }
    case Phase::hosting: {
        out.push_back({InfoTone::normal, facts.status.empty() ? std::string("Waiting for players...") : facts.status});
        if (addresses.empty()) {
            out.push_back({InfoTone::warn, "This machine has no network address: connect it to your network (port " + std::to_string(port) + ")."});
        } else {
            std::string list;
            for (const auto& a : addresses) list += (list.empty() ? "" : ", ") + join_text(a, port);
            out.push_back({InfoTone::ok, (addresses.size() == 1 ? "Others join with " : "Others join with one of ") + list + "."});
        }
        out.push_back({InfoTone::dim, kRouterNote});
        break;
    }
    case Phase::joining:
        out.push_back({InfoTone::normal, facts.status.empty() ? std::string("Connecting...") : facts.status});
        break;
    case Phase::playing:
        out.push_back({InfoTone::normal, "Playing a LAN game as player " + std::to_string(facts.slot + 1) + " of " + std::to_string(facts.players) +
                                             " (input delay " + std::to_string(facts.delay) + " steps)."});
        if (facts.desync) out.push_back({InfoTone::error, "Desync at step " + std::to_string(static_cast<unsigned long long>(*facts.desync)) + "."});
        out.push_back({InfoTone::dim, facts.host ? "You host: when you leave, the others play on alone." : "When the host leaves, you play on alone."});
        if (facts.slot >= 2) out.push_back({InfoTone::dim, kNoSaveNote});
        break;
    }
    return out;
}

std::string LanPage::trace(const Facts& facts) {
    std::string line;
    switch (facts.phase) {
    case Phase::idle: line = error_.empty() ? "lan: idle" : "lan: error: " + error_; break;
    case Phase::hosting: line = "lan: hosting on port " + std::to_string(port) + ": " + facts.status; break;
    case Phase::joining: line = "lan: joining: " + facts.status; break;
    case Phase::playing: line = "lan: playing as player " + std::to_string(facts.slot + 1) + " of " + std::to_string(facts.players); break;
    }
    // (Nothing typed is logged: "Connecting to <address>:61046...", "\"<address>\" is no address".)
    if (!typed_.empty()) {
        const std::string mark = typed_.back() == ':' ? "<address>:" : "\"<address>\"";
        for (auto at = line.find(typed_); at != std::string::npos; at = line.find(typed_, at + mark.size())) line.replace(at, typed_.size(), mark);
    }
    if (traced_.empty() && line == "lan: idle") traced_ = line; // (the start says nothing)
    if (line == traced_) return {};
    traced_ = line;
    return line;
}

} // namespace dw4::game::lan
