#include "direct.hpp"
#include "transport.hpp"
#include "wire.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#if defined(DW4_DIRECT_JNI)
#include <SDL3/SDL_system.h>
#include <jni.h>
#elif defined(__APPLE__)
#include <CommonCrypto/CommonHMAC.h>
#elif !defined(__ANDROID__)
#include <openssl/hmac.h>
#endif
#endif

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <utility>

namespace dw4::game::online {
namespace {
using Bytes = std::span<const std::uint8_t>;
using Secret = std::array<std::uint8_t, 32>;
constexpr std::array<std::uint8_t, 4> kRegistration{'D', '4', 'U', '1'};
constexpr std::array<std::uint8_t, 4> kMagic{'D', '4', 'P', '1'};
// magic | inst | visit | from | to | sequence | ack | first tick | count | pads | HMAC-SHA256
constexpr std::size_t kHeader = 4 + 4 + 4 + 1 + 1 + 8 + 8 + 4 + 1;
constexpr std::size_t kMaxPads = wire::kMaxInputPads;
constexpr std::size_t kMaxPacket = kHeader + kMaxPads * kWirePadBytes + Secret{}.size();
constexpr double kTimeout = 2.0;

#if defined(DW4_DIRECT_JNI)
// One javax.crypto.Mac per peer. doFinal resets the Mac with the same key.
// The session always calls this on its own thread. No per-packet class lookup.
struct AndroidMac {
    jobject mac{};
    jmethodID finish{};

    ~AndroidMac() {
        if (mac)
            if (auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv())) env->DeleteGlobalRef(mac);
    }
    bool init(JNIEnv* env, const Secret& key) {
        const auto cls = env->FindClass("javax/crypto/Mac");
        if (!cls) return false;
        const auto spec = env->FindClass("javax/crypto/spec/SecretKeySpec");
        if (!spec) return false;
        const auto get = env->GetStaticMethodID(cls, "getInstance", "(Ljava/lang/String;)Ljavax/crypto/Mac;");
        if (!get) return false;
        const auto ctor = env->GetMethodID(spec, "<init>", "([BLjava/lang/String;)V");
        if (!ctor) return false;
        const auto set = env->GetMethodID(cls, "init", "(Ljava/security/Key;)V");
        if (!set) return false;
        finish = env->GetMethodID(cls, "doFinal", "([B)[B");
        if (!finish) return false;
        const auto algorithm = env->NewStringUTF("HmacSHA256");
        if (!algorithm) return false;
        const auto bytes = env->NewByteArray(jsize(key.size()));
        if (!bytes) return false;
        env->SetByteArrayRegion(bytes, 0, jsize(key.size()), reinterpret_cast<const jbyte*>(key.data()));
        if (env->ExceptionCheck()) return false;
        const auto instance = env->CallStaticObjectMethod(cls, get, algorithm);
        if (env->ExceptionCheck() || !instance) return false;
        const auto secret = env->NewObject(spec, ctor, bytes, algorithm);
        if (env->ExceptionCheck() || !secret) return false;
        env->CallVoidMethod(instance, set, secret);
        if (env->ExceptionCheck()) return false;
        mac = env->NewGlobalRef(instance);
        return mac != nullptr;
    }
    bool sign(const Secret& key, Bytes data, Secret& tag) {
        auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        if (!env) return false;
        if (env->PushLocalFrame(12) < 0) {
            env->ExceptionClear();
            return false;
        }
        bool ok = false;
        if (mac || init(env, key)) {
            if (auto bytes = env->NewByteArray(jsize(data.size()))) {
                env->SetByteArrayRegion(bytes, 0, jsize(data.size()), reinterpret_cast<const jbyte*>(data.data()));
                if (!env->ExceptionCheck()) {
                    auto result = static_cast<jbyteArray>(env->CallObjectMethod(mac, finish, bytes));
                    if (!env->ExceptionCheck() && result && env->GetArrayLength(result) == jsize(tag.size())) {
                        env->GetByteArrayRegion(result, 0, jsize(tag.size()), reinterpret_cast<jbyte*>(tag.data()));
                        ok = !env->ExceptionCheck();
                    }
                }
            }
        }
        if (env->ExceptionCheck()) env->ExceptionClear();
        env->PopLocalFrame(nullptr);
        return ok;
    }
};
#endif

struct PeerInfo {
    TransportEndpoint endpoint;
    Secret key{};
    bool operator==(const PeerInfo&) const = default;
};

struct Peer {
    explicit Peer(const PeerInfo& p) : info(p) {}
    PeerInfo info;
    std::uint64_t sent{}, received{}, acknowledged{};
    double last_ack{}, next_probe{};
    bool active{};
    struct Sample { std::uint32_t tick; WirePad pad; };
    std::array<std::optional<Sample>, 128> hints{};
    // Prediction only. A new endpoint, key or visit gets an empty tail.
    std::array<WirePad, 2> tail{};
    std::size_t tail_size{};
    std::uint64_t tail_end{};
#if defined(DW4_DIRECT_JNI)
    AndroidMac mac;
#endif
    bool sign(Bytes data, Secret& tag) {
        auto& key = info.key;
#ifdef _WIN32
        return BCRYPT_SUCCESS(BCryptHash(BCRYPT_HMAC_SHA256_ALG_HANDLE, key.data(), ULONG(key.size()),
            const_cast<PUCHAR>(data.data()), ULONG(data.size()), tag.data(), ULONG(tag.size())));
#elif defined(DW4_DIRECT_JNI)
        return mac.sign(key, data, tag);
#elif defined(__ANDROID__)
        return false; // Standalone NDK probes without a Java VM.
#elif defined(__APPLE__)
        CCHmac(kCCHmacAlgSHA256, key.data(), key.size(), data.data(), data.size(), tag.data());
        return true;
#else
        unsigned int size{};
        return HMAC(EVP_sha256(), key.data(), int(key.size()), data.data(), data.size(), tag.data(), &size)
            && size == tag.size();
#endif
    }
    bool authentic(Bytes packet) {
        Secret tag{};
        if (!sign(packet.first(packet.size() - tag.size()), tag)) return false;
        const auto provided = packet.last(tag.size());
        volatile unsigned diff = 0;
        for (std::size_t i = 0; i < tag.size(); ++i) diff = diff | unsigned(tag[i] ^ provided[i]);
        return diff == 0;
    }
};

#ifdef _WIN32
using Socket = SOCKET;
using AddressLength = int;
constexpr Socket kInvalid = INVALID_SOCKET;
void close_socket(Socket socket) { closesocket(socket); }
bool nonblocking(Socket socket) {
    u_long flag = 1;
    return ioctlsocket(socket, FIONBIO, &flag) == 0;
}
#else
using Socket = int;
using AddressLength = socklen_t;
constexpr Socket kInvalid = -1;
void close_socket(Socket socket) { ::close(socket); }
bool nonblocking(Socket socket) {
    const auto flags = fcntl(socket, F_GETFL);
    return flags >= 0 && fcntl(socket, F_SETFL, flags | O_NONBLOCK) == 0;
}
#endif

bool valid_address(const TransportEndpoint& peer) {
    const auto& ip = peer.address;
    if (!peer.port) return false;
    if (peer.length == 4) return ip[0] != 0 && ip[0] < 224;
    return peer.length == 16 && ip[0] != 0xff && std::any_of(ip.begin(), ip.end(), [](auto b) { return b != 0; });
}

bool matches(const TransportEndpoint& peer, const sockaddr_storage& addr) {
    if (peer.length == 4 && addr.ss_family == AF_INET) {
        const auto& ip = reinterpret_cast<const sockaddr_in&>(addr);
        return peer.port == ntohs(ip.sin_port) && !std::memcmp(&ip.sin_addr, peer.address.data(), 4);
    }
    if (peer.length == 16 && addr.ss_family == AF_INET6) {
        const auto& ip = reinterpret_cast<const sockaddr_in6&>(addr);
        return peer.port == ntohs(ip.sin6_port) && !std::memcmp(&ip.sin6_addr, peer.address.data(), 16);
    }
    return false;
}

bool transmit(Socket s, const TransportEndpoint& target, Bytes packet) {
    const auto* data = reinterpret_cast<const char*>(packet.data());
    if (target.length == 4) {
        sockaddr_in ip{};
        ip.sin_family = AF_INET;
        ip.sin_port = htons(target.port);
        std::memcpy(&ip.sin_addr, target.address.data(), 4);
        return ::sendto(s, data, int(packet.size()), 0, reinterpret_cast<const sockaddr*>(&ip), sizeof ip) == int(packet.size());
    } else {
        sockaddr_in6 ip{};
        ip.sin6_family = AF_INET6;
        ip.sin6_port = htons(target.port);
        std::memcpy(&ip.sin6_addr, target.address.data(), 16);
        return ::sendto(s, data, int(packet.size()), 0, reinterpret_cast<const sockaddr*>(&ip), sizeof ip) == int(packet.size());
    }
}

bool recent(std::uint32_t tick, std::uint32_t cursor) {
    return std::uint64_t(tick) + 32 >= cursor && tick <= std::uint64_t(cursor) + 64;
}
} // namespace

struct DirectLink::Impl {
    Socket socket{kInvalid};
    TransportEndpoint relay;
    std::array<std::uint8_t, 4 + Secret{}.size()> registration{};
    bool registered{};
    double next_registration{};
    std::uint32_t inst{}, visit{}, cursor{};
    int own_slot{-1};
    std::array<std::unique_ptr<Peer>, 4> links;
    Window window;

    ~Impl() { if (socket != kInvalid) close_socket(socket); }
    void enter(std::uint32_t instance, std::uint32_t stage, int slot) {
        if (inst == instance && visit == stage && own_slot == slot) return;
        links = {};
        inst = instance;
        visit = stage;
        own_slot = slot;
    }
    void send(int dest, std::uint32_t first, std::span<const WirePad> pads) {
        auto& peer = *links[dest];
        if (peer.sent == std::numeric_limits<std::uint64_t>::max()) return;
        // A later packet supersedes a reordered one. Carry the last two
        // contiguous inputs in the ordinary one-pad packet so they survive
        // short gaps too. Never extend catch-up batches or empty probes.
        std::array<WirePad, 3> buffer;
        if (pads.size() == 1) {
            const auto& p = pads.front();
            if (first != peer.tail_end || !recent(first - std::uint32_t(peer.tail_size), cursor)) peer.tail_size = 0;
            std::copy_n(peer.tail.begin(), peer.tail_size, buffer.begin());
            buffer[peer.tail_size] = p;
            const std::size_t count = peer.tail_size + 1;
            peer.tail_end = std::uint64_t(first) + 1;
            first -= std::uint32_t(peer.tail_size);
            pads = std::span(buffer).first(count);
            peer.tail_size = std::min(peer.tail.size(), count);
            std::copy_n(buffer.begin() + (count - peer.tail_size), peer.tail_size, peer.tail.begin());
            // A malformed pad is rejected by the receiver and must never
            // invalidate the next samples along with it.
            for (auto v : {p.lx, p.ly, p.rx, p.ry}) if (v < -kStickSteps || v > kStickSteps) peer.tail_size = 0;
        } else if (!pads.empty()) peer.tail_size = 0;
        wire::Writer w;
        w.out.reserve(kMaxPacket);
        w.raw(kMagic);
        w.u32(inst);
        w.u32(visit);
        w.u8(std::uint8_t(own_slot));
        w.u8(std::uint8_t(dest));
        w.u64(++peer.sent);
        w.u64(peer.received);
        w.u32(first);
        w.u8(std::uint8_t(pads.size()));
        for (const auto& pad : pads) w.pad(pad);
        Secret tag{};
        if (!peer.sign(w.out, tag)) return;
        w.raw(tag);
        if (transmit(socket, peer.info.endpoint, w.out)) window.sent += unsigned(pads.size());
    }
    void receive(double now, const sockaddr_storage& source, Bytes packet) {
        // Bound and check all lengths before the reader touches the packet.
        if (packet.size() < kHeader + Secret{}.size() || packet.size() > kMaxPacket ||
            !std::equal(kMagic.begin(), kMagic.end(), packet.begin())) return;
        wire::Reader r{packet, kMagic.size()};
        if (r.u32() != inst || r.u32() != visit) return;
        const auto slot = r.u8();
        if (slot >= links.size() || !links[slot] || r.u8() != own_slot) return;
        auto& peer = *links[slot];
        const auto sequence = r.u64();
        const auto ack = r.u64();
        const auto first = r.u32();
        const auto count = r.u8();
        if (count > kMaxPads || packet.size() != kHeader + count * kWirePadBytes + Secret{}.size() ||
            sequence <= peer.received || ack > peer.sent || !matches(peer.info.endpoint, source) || !recent(first, cursor) ||
            std::uint64_t(first) + count > std::uint64_t(std::numeric_limits<std::uint32_t>::max()) + 1 ||
            (count && !recent(first + count - 1, cursor)) || !peer.authentic(packet)) return;
        std::array<WirePad, kMaxPads> pads;
        for (int i = 0; i < count; ++i) {
            pads[i] = r.pad();
            const auto& p = pads[i];
            for (auto v : {p.lx, p.ly, p.rx, p.ry}) if (v < -kStickSteps || v > kStickSteps) return;
        }
        peer.received = sequence;
        // A signed probe alone may come over a one-way path. Only an
        // advancing echo of our own sequence proves the return path works.
        if (ack > peer.acknowledged) {
            peer.acknowledged = ack;
            peer.last_ack = now;
            peer.active = true;
        }
        if (!peer.active) return;
        window.received += count;
        for (int i = 0; i < count; ++i) {
            const auto tick = first + i;
            peer.hints[tick % peer.hints.size()] = Peer::Sample{tick, pads[i]};
        }
    }
};

DirectLink::DirectLink() = default;
DirectLink::~DirectLink() = default;
DirectLink::DirectLink(DirectLink&&) noexcept = default;
DirectLink& DirectLink::operator=(DirectLink&&) noexcept = default;

bool DirectLink::open(const Transport& tcp) {
    close();
#if defined(__ANDROID__) && !defined(DW4_DIRECT_JNI)
    return false;
#endif
    const auto relay = tcp.peer_endpoint();
    if (!relay || !valid_address(*relay)) return false;
    auto link = std::make_unique<Impl>();
    link->relay = *relay;
    link->socket = ::socket(relay->length == 4 ? AF_INET : AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
    if (link->socket == kInvalid || !nonblocking(link->socket)) return false;
    impl_ = std::move(link);
    return true;
}

void DirectLink::close() { impl_.reset(); }

void DirectLink::forget(std::uint8_t slots) {
    if (!impl_ || !slots) return;
    if (impl_->own_slot >= 0 && impl_->own_slot < 4 && (slots & (1u << impl_->own_slot))) slots = 0x0f;
    for (int slot = 0; slot < 4; ++slot)
        if (slots & (1u << slot)) impl_->links[slot].reset();
}

bool DirectLink::cookie(Bytes payload) {
    if (!impl_ || payload.size() != Secret{}.size()) return false;
    auto& link = *impl_;
    std::copy(kRegistration.begin(), kRegistration.end(), link.registration.begin());
    std::copy(payload.begin(), payload.end(), link.registration.begin() + kRegistration.size());
    link.registered = true;
    link.next_registration = 0;
    link.links = {};
    return true;
}

bool DirectLink::peers(Bytes payload, std::uint32_t inst, std::uint32_t visit, int own_slot) {
    if (!impl_ || !impl_->registered || own_slot < 0 || own_slot >= 4) return false;
    std::array<std::optional<PeerInfo>, 4> incoming;
    try {
        wire::Reader r{payload};
        if (r.u32() != inst || r.u32() != visit) return false;
        const auto host = r.u8();
        const auto count = r.u8();
        if (host >= 4 || count > 3) return false;
        for (int i = 0; i < count; ++i) {
            const auto slot = r.u8();
            if (slot >= 4 || slot == own_slot || incoming[slot] || (host != own_slot && slot != host)) return false;
            PeerInfo info;
            auto& target = info.endpoint;
            target.length = r.u8();
            if (target.length != impl_->relay.length) return false;
            for (int j = 0; j < target.length; ++j) target.address[j] = r.u8();
            target.port = r.u16();
            if (!valid_address(target)) return false;
            for (auto& b : info.key) b = r.u8();
            incoming[slot] = info;
        }
        r.end();
    } catch (const wire::WireError&) {
        return false;
    }
    // A replacement list may change only one guest. Keep replay protection
    // and the transmit counter for every unchanged pair.
    impl_->enter(inst, visit, own_slot);
    for (int slot = 0; slot < 4; ++slot) {
        auto& peer = impl_->links[slot];
        const auto& next = incoming[slot];
        if (!next) peer.reset();
        else if (!peer || peer->info != *next) peer = std::make_unique<Peer>(*next);
    }
    return true;
}

void DirectLink::pump(double now, std::uint32_t inst, std::uint32_t visit, int own_slot, std::uint32_t tick) {
    if (!impl_ || !impl_->registered) return;
    auto& link = *impl_;
    link.enter(inst, visit, own_slot);
    link.cursor = tick;
    if (now >= link.next_registration) {
        transmit(link.socket, link.relay, link.registration);
        link.next_registration = now + 10;
    }
    for (int slot = 0; slot < 4; ++slot) {
        auto& peer = link.links[slot];
        if (!peer) continue;
        if (peer->active && now - peer->last_ack >= kTimeout) {
            peer->active = false;
            peer->acknowledged = peer->sent;
            peer->hints = {};
            peer->tail_size = 0;
        }
        if (now >= peer->next_probe) {
            link.send(slot, tick, {});
            peer->next_probe = now + (peer->active ? 1.0 : 0.25);
        }
    }
    // An extra byte catches truncation on Unix. Cap the receive work per
    // frame even when unknown endpoints send a burst.
    std::array<std::uint8_t, kMaxPacket + 1> buf;
    for (int i = 0; i < 64; ++i) {
        sockaddr_storage source{};
        AddressLength length = sizeof source;
        const auto n = ::recvfrom(link.socket, reinterpret_cast<char*>(buf.data()), int(buf.size()), 0,
                                  reinterpret_cast<sockaddr*>(&source), &length);
        if (n < 0) {
#ifdef _WIN32
            const auto error = WSAGetLastError();
            if (error == WSAECONNRESET || error == WSAEMSGSIZE) continue;
#endif
            break;
        }
        link.receive(now, source, Bytes(buf.data(), std::size_t(n)));
    }
}

void DirectLink::send(const wire::Input& input) {
    if (!impl_ || impl_->inst != input.inst || impl_->visit != input.visit ||
        input.pads.empty() || input.pads.size() > kMaxPads) return;
    for (int slot = 0; slot < 4; ++slot)
        if (impl_->links[slot] && impl_->links[slot]->active) impl_->send(slot, input.first, input.pads);
}

std::optional<WirePad> DirectLink::query(int slot, std::uint32_t tick) const {
    if (!impl_ || slot < 0 || slot >= 4 || !recent(tick, impl_->cursor)) return std::nullopt;
    const auto& peer = impl_->links[slot];
    if (!peer || !peer->active) return std::nullopt;
    const auto& hint = peer->hints[tick % peer->hints.size()];
    if (!hint || hint->tick != tick) return std::nullopt;
    return hint->pad;
}

std::uint8_t DirectLink::active_mask() const {
    std::uint8_t mask = 0;
    if (impl_)
        for (int slot = 0; slot < 4; ++slot)
            if (impl_->links[slot] && impl_->links[slot]->active) mask |= std::uint8_t(1u << slot);
    return mask;
}

DirectLink::Window DirectLink::take_window() {
    if (!impl_) return {};
    auto result = std::exchange(impl_->window, Window{});
    result.cookie = impl_->registered;
    for (const auto& peer : impl_->links) if (peer) ++result.peers;
    return result;
}
} // namespace dw4::game::online
