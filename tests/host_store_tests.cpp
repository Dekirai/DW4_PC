// The host stores (dw4/host_store.hpp, docs/ROLLBACK_D2.md) without an engine and without game data: who keeps an
// entry alive, when it goes, and what a failure leaves. The arena's half is in rollback_store_tests.cpp.
#include "dw4/host_store.hpp"

#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace dw4;

int checks = 0, failures = 0;
void check(bool ok, const char* what) {
    ++checks;
    if (ok) return;
    ++failures;
    std::printf("FAILED: %s\n", what);
}

struct Thing {
    static inline int alive = 0;
    int number = 0;
    explicit Thing(int n) : number(n) { ++alive; }
    ~Thing() { --alive; }
    Thing(const Thing&) = delete;
    Thing& operator=(const Thing&) = delete;
    std::size_t store_bytes() const { return 100; }
};
using Store = HostStore<Thing>;
using Ref = Store::Ref;

SourceKey entry_key(std::uint32_t entry, std::uint32_t instance = 0) {
    SourceKey key;
    key.kind = SourceKind::archive;
    key.mount = 1;
    key.entry = entry;
    key.instance = instance;
    return key;
}

// An engine as the store sees it: a client and the things its state names.
struct Client {
    StoreMembership member;
    std::vector<Ref> state;
    int drops = 0;

    Ref acquire(Store& store, const SourceKey& key, int number = 0) {
        StoreError error;
        const Ref ref = store.acquire(member.client(), key, [&] { return std::make_unique<Thing>(number); }, error);
        check(ref && !error, "an entry is made or found");
        return ref;
    }
    bool sweep(Store& store, SweepRule rule = SweepRule::confirmed) {
        return store.sweep(
            member.client(),
            [this](const auto& visit) {
                for (const Ref ref : state) visit(ref.get());
            },
            rule, [this] { ++drops; });
    }
};

void keys() {
    check(entry_key(1) == entry_key(1) && entry_key(1) < entry_key(2) && entry_key(1) < entry_key(1, 1), "the entry and the instance are part of a key");
    SourceKey a = entry_key(1), b = a;
    b.use = 1;
    check(a != b, "a stage bank and a common bank are two sources");
    b = a;
    b.kind = SourceKind::override_file;
    b.path = "x.igb";
    check(a != b, "a mod's file is another source than the disc's");
}

void found_again() {
    Store store;
    Client engine;
    const Ref a = engine.acquire(store, entry_key(1), 11);
    const Ref again = engine.acquire(store, entry_key(1), 12);
    check(a == again && a->number == 11 && Thing::alive == 1, "the same key gives the same object, made once");
    check(engine.acquire(store, entry_key(1, 1), 13) != a, "another instance is another object");
    check(store.find(entry_key(1)) == a && !store.find(entry_key(9)), "find tells what is there");
    check(store.source(a.get()) && *store.source(a.get()) == entry_key(1), "an object's source");
    const Thing foreign(5);
    check(!store.source(&foreign) && !store.pin(Ref(&foreign)) && !store.pin(Ref()), "a foreign object has no source and no pin");
    const auto counts = store.counts();
    check(counts.made == 2 && counts.found == 1 && counts.entries == 2 && counts.pinned == 0 && counts.bytes == 200, "the counts");
}

// Fault: another engine's documents are freed.
void two_clients() {
    Store store;
    Client one, two;
    const Ref shared = one.acquire(store, entry_key(1), 1);
    check(two.acquire(store, entry_key(1)) == shared, "two engines share an object");
    const Ref own = two.acquire(store, entry_key(2), 2);
    one.state = {shared};
    two.state = {shared, own};
    check(!one.sweep(store) && !two.sweep(store) && Thing::alive == 2, "named by both");
    one.state.clear();
    check(!one.sweep(store) && Thing::alive == 2, "one engine lets go, the other keeps it");
    check(!one.sweep(store, SweepRule::at_once) && Thing::alive == 2, "... also at once");
    two.state = {own};
    check(two.sweep(store) && two.drops == 1 && Thing::alive == 1 && own->number == 2, "the last one lets go");
}

// Fault: freed too early (then every correction reads the package again), or never.
void wrong_prediction() {
    Store store;
    Client engine;
    engine.acquire(store, entry_key(1), 1);
    check(store.unsettled(engine.member.client()), "acquired and not confirmed");
    int sweeps = 0;
    for (; sweeps < 31; ++sweeps) engine.sweep(store);
    check(Thing::alive == 1 && engine.drops == 0, "still there after 31 commits");
    const Ref again = engine.acquire(store, entry_key(1), 2);
    check(again->number == 1 && store.counts().made == 1, "a prediction that comes again reads nothing");
    for (sweeps = 0; sweeps < 32; ++sweeps) engine.sweep(store);
    check(Thing::alive == 1, "the 32 commits count from the last acquire");
    check(engine.sweep(store) && Thing::alive == 0 && engine.drops == 1, "gone after 33");
    check(!store.unsettled(engine.member.client()) && !engine.sweep(store) && engine.drops == 1, "nothing is left to look at");
}

void confirmed_then_gone() {
    Store store;
    Client engine;
    engine.state = {engine.acquire(store, entry_key(1), 1)};
    engine.sweep(store);
    check(!store.unsettled(engine.member.client()), "named: settled");
    engine.state.clear();
    check(engine.sweep(store) && Thing::alive == 0, "what was confirmed and is named no more goes with the next commit");

    // A prediction loads for the next stage what this stage still names.
    const Ref a = engine.acquire(store, entry_key(1), 1);
    engine.state = {a};
    engine.sweep(store);
    engine.acquire(store, entry_key(1));
    engine.state.clear();
    check(!engine.sweep(store) && Thing::alive == 1, "acquired again by a prediction: it stays over the stage's end");
    engine.state = {engine.acquire(store, entry_key(1))};
    check(engine.state[0] == a && !engine.sweep(store), "and the confirmed load finds it");
}

void at_once() {
    Store store;
    Client engine;
    engine.acquire(store, entry_key(1), 1);
    engine.state = {engine.acquire(store, entry_key(2), 2)};
    check(engine.sweep(store, SweepRule::at_once) && Thing::alive == 1 && store.find(entry_key(2)), "at once: what is not named goes");
}

// Fault: freed under a thread that reads it, or kept for good.
void pins() {
    Store store;
    Client engine;
    engine.state = {engine.acquire(store, entry_key(1), 1)};
    engine.sweep(store);
    auto pin = store.pin(engine.state[0]);
    check(pin && store.counts().pinned == 1, "a pin");
    engine.state.clear();
    check(!engine.sweep(store) && Thing::alive == 1, "a pinned entry stays");
    check(store.unsettled(engine.member.client()), "... and is looked at again");
    check(engine.acquire(store, entry_key(1), 2).get() == pin.get() && store.counts().made == 1, "... and can be found again");
    check(!engine.sweep(store, SweepRule::at_once), "... still pinned");
    pin.reset();
    check(engine.sweep(store) && Thing::alive == 0, "gone at the sweep after the last pin");

    // A listener that lets go of its pins before the release.
    engine.acquire(store, entry_key(1), 1);
    engine.acquire(store, entry_key(2), 2);
    pin = store.pin(store.find(entry_key(2)));
    check(store.sweep(engine.member.client(), [](const auto&) {}, SweepRule::at_once, [&] { pin.reset(); }) && Thing::alive == 0,
          "a pin given back before the release goes with it");
}

void ends() {
    Store store;
    Store::Pin pin;
    {
        Client engine;
        engine.state = {engine.acquire(store, entry_key(1), 1)};
        engine.acquire(store, entry_key(2), 2);
        pin = store.pin(engine.state[0]);
    }
    check(Thing::alive == 1 && store.counts().entries == 1, "an engine's end lets go of everything but the pinned");
    Client next;
    check(store.unsettled(next.member.client()), "the next engine sees what is left");
    pin.reset();
    check(next.sweep(store) && Thing::alive == 0, "and sweeps it");
}

// Fault: a failure is kept, or its text is lost.
void failures_kept() {
    Store store;
    Client engine;
    StoreError error;
    const auto fails = []() -> std::unique_ptr<Thing> { throw std::runtime_error("no such file"); };
    check(!store.acquire(engine.member.client(), entry_key(1), fails, error) && std::string(error.text) == "no such file", "a failure's text");
    check(store.counts().entries == 0 && !store.unsettled(engine.member.client()), "nothing is kept of a failure");
    const std::string text(1000, 'x');
    check(!store.acquire(engine.member.client(), entry_key(1), [&]() -> std::unique_ptr<Thing> { throw std::runtime_error(text); }, error) &&
              std::string(error.text) == std::string(sizeof(error.text) - 1, 'x'),
          "a long text is cut");
    check(!store.acquire(engine.member.client(), entry_key(1), [] { return std::unique_ptr<Thing>(); }, error) && error, "nothing made is a failure");
    check(store.acquire(engine.member.client(), entry_key(1), [] { return std::make_unique<Thing>(3); }, error) && !error, "the next try may succeed");
}

void adopted() {
    Store store;
    Client engine;
    const Ref a = store.adopt(engine.member.client(), entry_key(1), std::make_unique<Thing>(1));
    check(a && a->number == 1, "a value made elsewhere");
    check(store.adopt(engine.member.client(), entry_key(1), std::make_unique<Thing>(2)) == a && Thing::alive == 1, "the second one is dropped");
    check(!store.adopt(engine.member.client(), entry_key(2), nullptr), "no value, no entry");
}

void many_clients() {
    std::vector<std::unique_ptr<StoreMembership>> members;
    for (int i = 0; i < 64; ++i) members.push_back(std::make_unique<StoreMembership>());
    bool refused = false;
    try {
        StoreMembership one_more;
    } catch (const std::runtime_error&) {
        refused = true;
    }
    check(refused, "the 65th engine is refused");
    const auto client = members[17]->client();
    members[17].reset();
    StoreMembership next;
    check(next.client() == client, "a number is given out again");
}

} // namespace

int main() {
    keys();
    found_again();
    check(Thing::alive == 0, "a store's end frees everything");
    two_clients();
    wrong_prediction();
    confirmed_then_gone();
    at_once();
    pins();
    ends();
    failures_kept();
    adopted();
    many_clients();
    check(Thing::alive == 0, "nothing is left");
    std::printf("host store: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
