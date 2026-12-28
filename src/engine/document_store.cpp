// The engine's half of the documents' store (docs/ROLLBACK_D2.md): what is decoded from a stored document, where a
// load takes its document from, and what the state names in all the stores.
#include "dw4/engine/document_store.hpp"

#include "dw4/engine/engine.hpp"
#include "dw4/engine/managers.hpp"
#include "dw4/engine/sound_store.hpp"
#include "dw4/packages.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace dw4::engine {

// ---------------------------------------------------------------------------
// StoredDocument
// ---------------------------------------------------------------------------
StoredDocument::StoredDocument(IgbDocument document) : document_(std::move(document)) { document_.stored_.entry = this; }

const GeometryData* StoredDocument::geometry(std::uint32_t reference) const {
    if (const auto found = geometry_.find(reference); found != geometry_.end()) return &found->second;
    dw4::detail::store_thread();
    DW4_HOST_HEAP_SCOPE();
    return &geometry_.emplace(reference, decode_geometry(ObjectView(&document_, reference))).first->second;
}

const TransformSequence* StoredDocument::sequence(std::uint32_t reference) const {
    if (const auto found = sequences_.find(reference); found != sequences_.end()) return found->second.get();
    dw4::detail::store_thread();
    DW4_HOST_HEAP_SCOPE();
    return sequences_.emplace(reference, decode_sequence(ObjectView(&document_, reference))).first->second.get();
}

const ClipLibrary* StoredDocument::clips(std::uint32_t reference) const {
    if (const auto found = clips_.find(reference); found != clips_.end()) return &found->second;
    dw4::detail::store_thread();
    DW4_HOST_HEAP_SCOPE();
    return &clips_.try_emplace(reference, ObjectView(&document_, reference)).first->second;
}

std::size_t StoredDocument::store_bytes() const {
    std::size_t bytes = document_.bytes().size();
    for (const auto& [reference, g] : geometry_)
        bytes += (g.positions.capacity() + g.normals.capacity()) * sizeof(Vec3f) + (g.colors.capacity() + g.indices.capacity()) * 4 +
                 (g.texcoords.capacity() + g.weights.capacity()) * 4 + g.blend_indices.capacity();
    return bytes;
}

HostStore<StoredDocument>& document_store() {
    DW4_HOST_HEAP_SCOPE();
    static auto& store = *new HostStore<StoredDocument>();
    return store;
}

std::shared_ptr<const IgbDocument> pin_document(DocumentRef document) {
    auto pin = document_store().pin(StoreRef<StoredDocument>(StoredDocument::of(document.get())));
    if (!pin) return nullptr;
    const auto* const kept = &pin->document();
    return {std::move(pin), kept};
}

const SourceKey* document_source(const IgbDocument* document) {
    const auto* const stored = StoredDocument::of(document);
    return stored ? document_store().source(stored) : nullptr;
}

// ---------------------------------------------------------------------------
// The engine's loads
// ---------------------------------------------------------------------------
namespace {
// DW4_STORE_CHECK=1: a disc's file that is found is read again all the same, and other bytes end the program (tests, a
// long run now and then: the key must name the bytes).
bool store_check() {
    static const bool on = std::getenv("DW4_STORE_CHECK") != nullptr;
    return on;
}
void check_bytes(const IgbDocument& document, const std::vector<std::uint8_t>& bytes, const SourceKey& key) {
    if (std::ranges::equal(document.bytes(), bytes)) return;
    std::fprintf(stderr, "document store: archive %u entry %u has other bytes than the document it names\n", unsigned(key.archive),
                 unsigned(key.entry));
    std::abort();
}
DocumentRef document_of(StoreRef<StoredDocument> entry) { return entry ? DocumentRef(&entry->document()) : DocumentRef(); }
} // namespace

// Two loads of one file at a time are two documents, as they always were (each has its own nodes and its own number in
// the tick state): the smallest number that no document the state names has.
bool Engine::document_named(const SourceKey& key) const {
    const auto same = [&key](const IgbDocument* document) {
        const auto* const source = document_source(document);
        return source && *source == key;
    };
    if (same(loader_file_.document.get())) return true;
    if (const auto* text = get<TextCtlManager>(); text && same(text->font_document().get())) return true;
    return std::any_of(files_.begin(), files_.end(), [&same](const LoadedFile& file) { return same(file.document.get()); });
}

DocumentRef Engine::acquire_entry(const ResourceLocation& location) {
    SourceKey key;
    key.kind = SourceKind::archive;
    key.mount = resources_.mount();
    key.archive = location.archive_index;
    key.entry = location.entry_index;
    while (document_named(key)) ++key.instance;
    const auto read = [&] { return resources_.archives().at(location.archive_index).read(location.entry_index); };
    StoreError error;
    DocumentRef document;
    {
        DW4_HOST_HEAP_SCOPE();
        if (store_check())
            if (const auto known = document_store().find(key)) check_bytes(known->document(), read(), key);
        document = document_of(document_store().acquire(
            stores_.client(), key, [&] { return std::make_unique<StoredDocument>(read_igb_document(read())); }, error));
    }
    if (!document) throw std::runtime_error(error.text);
    return document;
}

DocumentRef Engine::acquire_document(std::string_view path) {
    if (!resources_.override_for(path)) {
        if (const auto* record = resources_.catalog().find(path); record && record->location) return acquire_entry(*record->location);
        static_cast<void>(resources_.read(path)); // (it says what is wrong with the path)
        throw std::runtime_error("no such file: " + std::string(path));
    }
    // A mod's file may change while the game runs: it is read every time, and a document is shared only with equal bytes.
    StoreError error;
    DocumentRef document;
    {
        DW4_HOST_HEAP_SCOPE();
        try {
            SourceKey key;
            key.kind = SourceKind::override_file;
            key.mount = resources_.mount();
            key.path = path;
            auto bytes = resources_.read(path);
            for (;; ++key.instance) {
                if (document_named(key)) continue;
                const auto known = document_store().find(key);
                if (!known || std::ranges::equal(known->document().bytes(), bytes)) break;
            }
            document = document_of(document_store().acquire(
                stores_.client(), key, [&] { return std::make_unique<StoredDocument>(read_igb_document(std::move(bytes))); }, error));
        } catch (const std::exception& e) {
            std::snprintf(error.text, sizeof(error.text), "%s", e.what());
        }
    }
    if (!document) throw std::runtime_error(error.text);
    return document;
}

DocumentRef Engine::acquire_member(const PackageMember& member) {
    check_package_member(resources_, member);
    return acquire_entry(*member.location);
}

void Engine::store_roots(StoreRoots& roots) const {
    for (const auto& file : files_)
        if (file.document) roots.documents.push_back(file.document.get());
    if (loader_file_.document) roots.documents.push_back(loader_file_.document.get());
    if (const auto* text = get<TextCtlManager>(); text && text->font_document()) roots.documents.push_back(text->font_document().get());
    if (const auto* sound = get<SoundManager>()) sound->store_roots(roots);
}

void Engine::sweep_stores(SweepRule rule, const std::function<void()>& before_release) {
    DW4_HOST_HEAP_SCOPE();
    StoreRoots roots;
    store_roots(roots);
    document_store().sweep(
        stores_.client(),
        [&roots](const auto& visit) {
            for (const auto* document : roots.documents)
                if (const auto* stored = StoredDocument::of(document)) visit(stored);
        },
        rule, [&before_release] {
            if (before_release) before_release();
        });
    // (Nothing of the host points into a bank or a stream file.)
    sweep_sound_stores(stores_.client(), roots, rule);
    // (In the arena every commit sweeps, and nothing here may write the state.)
    if (home_heap()) return;
    if (auto* sound = get<SoundManager>()) sound->set_stores_moved(!roots.sound_settled);
}

void Engine::settle_stores() {
    if (home_heap()) return;
    const auto* sound = get<SoundManager>();
    if ((sound && sound->stores_moved()) || document_store().unsettled(stores_.client()) || sound_stores_unsettled(stores_.client()))
        sweep_stores(SweepRule::at_once, nullptr);
}

} // namespace dw4::engine
