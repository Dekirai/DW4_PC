#pragma once

// The documents an engine loads, and what is computed from one document alone (docs/ROLLBACK_D2.md): kept once in the
// host's store, named by plain references in the state. A tool's, a figure's or a test's own document is not in it;
// for one of those SceneCache and AnimationDatabase decode for themselves.

#include "dw4/engine/actor.hpp"
#include "dw4/engine/scene_graph.hpp"
#include "dw4/engine/store_roots.hpp"
#include "dw4/host_store.hpp"
#include "dw4/igb_document.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>

namespace dw4::engine {

using DocumentRef = StoreRef<IgbDocument>;

// A document and its derived data, each part decoded at its first use. Main thread only, except document(), which a
// thread with a pin may read. Never moved: the document points back.
class StoredDocument {
public:
    explicit StoredDocument(IgbDocument document);
    StoredDocument(const StoredDocument&) = delete;
    StoredDocument& operator=(const StoredDocument&) = delete;

    const IgbDocument& document() const noexcept { return document_; }
    // By the object's reference in the document.
    const GeometryData* geometry(std::uint32_t reference) const;     // an igGeometryAttr1_5
    const TransformSequence* sequence(std::uint32_t reference) const; // an igTransform's sequence (null: another type)
    const ClipLibrary* clips(std::uint32_t reference) const;         // an igAnimationDatabase
    std::size_t store_bytes() const; // the file and the decoded geometry (StoreCounts::bytes)

    static const StoredDocument* of(const IgbDocument* document) noexcept { return document ? document->stored() : nullptr; }

private:
    IgbDocument document_;
    // (Elements that stay where they are: the state names them.)
    mutable std::unordered_map<std::uint32_t, GeometryData> geometry_;
    mutable std::unordered_map<std::uint32_t, std::unique_ptr<const TransformSequence>> sequences_;
    mutable std::unordered_map<std::uint32_t, ClipLibrary> clips_;
};

// Made at the first call, on the host heap, and never destroyed (EngineHome makes it before a session).
HostStore<StoredDocument>& document_store();

// For a host thread or a host cache: the document stays while the pin lives. Null for a document that is not the
// store's, which nobody but its owner can keep.
std::shared_ptr<const IgbDocument> pin_document(DocumentRef document);
// Where a document came from; null as above.
const SourceKey* document_source(const IgbDocument* document);

} // namespace dw4::engine
