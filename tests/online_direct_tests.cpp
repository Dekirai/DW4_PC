#include "online/direct.hpp"
#include "online/transport.hpp"
#include "online/wire.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include <iostream>
#include <stdexcept>

namespace {
using namespace dw4::game::online;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

void disconnected() {
    auto pipe = make_memory_pipe();
    DirectLink link;
    CHECK(!link.open(*pipe.client));
    CHECK(!link.cookie({}));
    CHECK(!link.peers({}, 1, 2, 0));
    link.pump(0, 1, 2, 0, 12);
    link.send({1, 2, 12, {WirePad{}}});
    CHECK(!link.active_mask());
    CHECK(!link.query(1, 12));
}

#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket kInvalid = INVALID_SOCKET;
#else
using Socket = int;
constexpr Socket kInvalid = -1;
#endif
using Packet = std::vector<std::uint8_t>;

struct UDP {
    Socket socket = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in local{};

    explicit UDP(int port) {
        CHECK(socket != kInvalid);
        local.sin_family = AF_INET;
        local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        local.sin_port = htons(std::uint16_t(port));
        CHECK(::bind(socket, reinterpret_cast<sockaddr*>(&local), sizeof local) == 0);
        socklen_t len = sizeof local;
        CHECK(::getsockname(socket, reinterpret_cast<sockaddr*>(&local), &len) == 0);
    }
    ~UDP() {
#ifdef _WIN32
        closesocket(socket);
#else
        ::close(socket);
#endif
    }
    Packet receive(sockaddr_in& from) const {
        fd_set read;
        FD_ZERO(&read);
        FD_SET(socket, &read);
        timeval timeout{2, 0};
        CHECK(::select(int(socket) + 1, &read, nullptr, nullptr, &timeout) == 1);
        Packet data(512);
        socklen_t len = sizeof from;
        const auto n = ::recvfrom(socket, reinterpret_cast<char*>(data.data()), int(data.size()), 0,
                                  reinterpret_cast<sockaddr*>(&from), &len);
        CHECK(n > 0);
        data.resize(std::size_t(n));
        return data;
    }
    void send(const sockaddr_in& to, const Packet& data) const {
        CHECK(::sendto(socket, reinterpret_cast<const char*>(data.data()), int(data.size()), 0,
                       reinterpret_cast<const sockaddr*>(&to), sizeof to) == int(data.size()));
    }
};

struct Participant {
    std::unique_ptr<Transport> tcp, server;
    DirectLink link;
    sockaddr_in udp{};
    int slot;

    Participant(LoopbackListener& listener, UDP& relay, int id) : slot(id) {
        std::string error;
        tcp = connect_tcp("127.0.0.1", listener.port(), 2000, error);
        CHECK(tcp);
        server = listener.accept();
        CHECK(server);
        CHECK(tcp->peer_endpoint()->port == listener.port());
        CHECK(link.open(*tcp));
        const Packet cookie(32, std::uint8_t(id + 10));
        CHECK(!link.cookie(Packet(31)));
        CHECK(link.cookie(cookie));
        pump(0);
        const auto data = relay.receive(udp);
        CHECK(data.size() == 36 && std::equal(cookie.begin(), cookie.end(), data.begin() + 4));
        CHECK(std::string(data.begin(), data.begin() + 4) == "D4U1");
    }
    void pump(double now = 0.5, std::uint32_t tick = 64) { link.pump(now, 123, 8, slot, tick); }
    bool peers(const Packet& data) { return link.peers(data, 123, 8, slot); }
};

Packet list(int slot, const sockaddr_in& addr, int key = 1) {
    wire::Writer w;
    w.u32(123);
    w.u32(8);
    w.u8(2); // host
    w.u8(slot < 0 ? 0 : 1);
    if (slot >= 0) {
        w.u8(std::uint8_t(slot));
        w.u8(4);
        w.u8(127);
        w.u8(0);
        w.u8(0);
        w.u8(1);
        w.u16(ntohs(addr.sin_port));
        for (int i = 0; i < 32; ++i) w.u8(std::uint8_t(i + key));
    }
    return w.out;
}

template<class Ready>
void until(Ready ready) {
    for (int n = 0; n < 100; ++n) {
        if (ready()) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    CHECK(ready());
}

void direct_pair(LoopbackListener& listener, UDP& relay) {
    Participant host(listener, relay, 2), guest(listener, relay, 1);
    const auto to_host = list(2, host.udp);
    CHECK(!guest.peers(list(1, host.udp))); // self
    CHECK(!guest.peers(list(0, host.udp))); // another guest
    CHECK(!guest.peers(list(4, host.udp)));
    CHECK(!guest.peers(list(2, {})));
    CHECK(!guest.link.peers(to_host, 123, 7, 1));
    CHECK(!guest.link.peers(to_host, 125, 8, 1));
    for (std::size_t n = 0; n < to_host.size(); ++n)
        CHECK(!guest.peers(Packet(to_host.begin(), to_host.begin() + n)));
    auto extra = to_host;
    extra.push_back(1);
    CHECK(!guest.peers(extra));
    CHECK(guest.peers(to_host));
    CHECK(host.peers(list(1, guest.udp)));
    double now = 0.1;
    until([&] {
        host.pump(now);
        guest.pump(now);
        now += 0.05;
        return host.link.active_mask() == 2 && guest.link.active_mask() == 4;
    });
    const WirePad a{0x4321, -74, 74, -1, 23}, b{0x0202};
    host.link.send({123, 8, 65, {a, b}});
    guest.link.send({123, 8, 66, {b, a}});
    until([&] {
        host.pump(now);
        guest.pump(now);
        return host.link.query(1, 67) == a && guest.link.query(2, 66) == b;
    });
    CHECK(guest.link.query(2, 65) == a);
    CHECK(host.link.query(1, 66) == b);
    CHECK(!host.link.query(-1, 65));
    CHECK(!host.link.query(2, 65));
    CHECK(!host.link.query(4, 65));
    const auto window = guest.link.take_window();
    CHECK(window.cookie && window.peers == 1 && window.sent == 2 && window.received == 2);
    CHECK(guest.link.take_window().received == 0);
    CHECK(guest.peers(to_host));
    CHECK(guest.link.query(2, 65) == a); // same list preserves state
    guest.link.forget(1u << 3);
    CHECK(guest.link.query(2, 65) == a);
    guest.link.forget(1u << 2);
    CHECK(!guest.link.active_mask() && !guest.link.query(2, 65));
    CHECK(guest.peers(list(2, host.udp, 42)));
    CHECK(!guest.link.active_mask() && !guest.link.query(2, 65));
    host.link.pump(now, 123, 9, 2, 64);
    CHECK(!host.link.active_mask() && !host.link.query(1, 67));
    guest.link.close();
    CHECK(!guest.peers(to_host));
    host.link.pump(10.1, 0, 0, -1, 0);
    sockaddr_in from{};
    CHECK(relay.receive(from).size() == 36);
    CHECK(from.sin_port == host.udp.sin_port);
}

// A forwarding socket allows a packet to be inspected, delayed and delivered
// twice from the expected endpoint, without a test hook in the game.
void packet_checks(LoopbackListener& listener, UDP& relay) {
    UDP proxy(0);
    Participant host(listener, relay, 2), guest(listener, relay, 1);
    CHECK(host.peers(list(1, proxy.local)));
    CHECK(guest.peers(list(2, proxy.local)));
    sockaddr_in source{};
    host.pump(0.1);
    const auto hello = proxy.receive(source);
    CHECK(source.sin_port == host.udp.sin_port);
    // HMAC-SHA256 with key bytes 1..32, independently computed using .NET.
    const std::array<std::uint8_t, 32> expected{
        0x8b, 0xbe, 0x5a, 0x5d, 0xf5, 0x71, 0x4d, 0x91, 0xcf, 0xc1, 0xa3, 0x58, 0xe3, 0x6a, 0x61, 0xb9,
        0xef, 0xb3, 0x7a, 0xc4, 0x8d, 0xba, 0xd2, 0x76, 0x39, 0x2e, 0xf6, 0x15, 0x99, 0xa0, 0x49, 0xe7};
    CHECK(hello.size() == 67 && std::equal(expected.begin(), expected.end(), hello.begin() + 35));
    proxy.send(guest.udp, hello);
    guest.pump(0.1);
    const auto reply = proxy.receive(source);
    CHECK(source.sin_port == guest.udp.sin_port);
    proxy.send(host.udp, reply);
    host.pump(0.1);
    CHECK(!guest.link.active_mask() && !host.link.active_mask());
    guest.pump(0.4);
    proxy.send(host.udp, proxy.receive(source)); // acknowledges the first host probe
    host.pump(0.4);
    const auto ack = proxy.receive(source);
    until([&] { host.pump(); return host.link.active_mask() == 2; });
    const WirePad a{0x0011, 0, 1, 2, 3}, b{0x0200};
    host.link.send({123, 8, 67, {a}});
    const auto first = proxy.receive(source);
    relay.send(guest.udp, first); // authentic bytes from wrong port
    auto edited = first;
    edited[35] ^= 1;
    proxy.send(guest.udp, edited);
    edited = first;
    edited.back() ^= 1;
    proxy.send(guest.udp, edited);
    proxy.send(guest.udp, Packet(512, 0));
    proxy.send(guest.udp, Packet(first.begin(), first.end() - 1));
    proxy.send(guest.udp, ack);
    until([&] { guest.pump(); return guest.link.active_mask() == 4; });
    CHECK(!guest.link.query(2, 67));
    proxy.send(guest.udp, first);
    until([&] { guest.pump(); return guest.link.query(2, 67) == a; });
    host.link.send({123, 8, 67, {b}});
    const auto second = proxy.receive(source);
    proxy.send(guest.udp, second);
    until([&] { guest.pump(); return guest.link.query(2, 67) == b; });
    CHECK(guest.peers(list(2, proxy.local)));
    proxy.send(guest.udp, first); // stale sequence must not replace the newer hint
    host.link.send({123, 8, 68, {{0, 75}}}); // illegal stick value
    proxy.send(guest.udp, proxy.receive(source));
    host.link.send({123, 8, 69, {a}});
    proxy.send(guest.udp, proxy.receive(source));
    until([&] { guest.pump(); return guest.link.query(2, 69) == a; });
    CHECK(guest.link.query(2, 67) == b && !guest.link.query(2, 68));
    host.link.send({123, 8, 70, {b}});
    const auto delayed = proxy.receive(source);
    host.link.send({123, 8, 71, {a}});
    proxy.receive(source); // drop
    CHECK(!guest.link.query(2, 70) && !guest.link.query(2, 71));
    host.link.send({123, 8, 72, {b}});
    const auto recovered = proxy.receive(source);
    CHECK(recovered.size() == first.size() + 2 * kWirePadBytes);
    proxy.send(guest.udp, recovered);
    until([&] { guest.pump(); return guest.link.query(2, 72) == b; });
    CHECK(guest.link.query(2, 70) == b && guest.link.query(2, 71) == a);
    proxy.send(guest.udp, delayed);
    host.link.send({123, 8, 76, {a}});
    const auto gap = proxy.receive(source);
    CHECK(gap.size() == first.size()); // no fabricated ticks after a jump
    proxy.send(guest.udp, gap);
    until([&] { guest.pump(); return guest.link.query(2, 76) == a; });
    CHECK(!guest.link.query(2, 74) && !guest.link.query(2, 75));
    guest.pump(0.6, 101);
    CHECK(!guest.link.query(2, 67)); // cursor has moved past the window
    proxy.send(guest.udp, second);
    guest.pump(2.6);
    CHECK(!guest.link.active_mask() && !guest.link.query(2, 69));
    host.link.forget(1u << 2);
    CHECK(!host.link.active_mask() && !host.link.take_window().peers);
    CHECK(host.peers(list(-1, {})));
    CHECK(!host.link.active_mask());
}

void blocked_datagrams(LoopbackListener& listener, UDP& relay) {
    UDP proxy(0);
    Participant host(listener, relay, 2), guest(listener, relay, 1);
    CHECK(host.peers(list(1, proxy.local)));
    CHECK(guest.peers(list(2, proxy.local)));
    sockaddr_in source{};
    for (int i = 1; i <= 20; ++i) {
        const auto now = i * 0.3;
        host.pump(now);
        const auto probe = proxy.receive(source);
        // Drop everything, then allow just one direction for three seconds.
        if (i > 10) proxy.send(guest.udp, probe);
        guest.pump(now);
        proxy.receive(source);
        host.link.send({123, 8, 64, {WirePad{1}}});
        guest.link.send({123, 8, 64, {WirePad{2}}});
        CHECK(!host.link.active_mask() && !guest.link.active_mask());
        CHECK(!host.link.query(1, 64) && !guest.link.query(2, 64));
    }
    CHECK(!guest.link.take_window().sent && !host.link.take_window().sent);
    // Same TCP transports still carry the authoritative stream.
    const Packet message{1, 2, 3, 4};
    CHECK(host.server->send(message));
    Packet data;
    until([&] { CHECK(host.tcp->receive(data)); return data == message; });
}

}

int main() {
    try {
        disconnected();
        LoopbackListener listener(43000, 43500);
        CHECK(listener.port());
        UDP relay(listener.port());
        direct_pair(listener, relay);
        packet_checks(listener, relay);
        blocked_datagrams(listener, relay);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
