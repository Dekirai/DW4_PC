// The banks and stream files in the host's stores (dw4/engine/sound_store.hpp).
#include "dw4/engine/sound_store.hpp"

#include "dw4/engine/document_store.hpp"
#include "dw4/engine/managers.hpp"

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace dw4::engine {

HostStore<sndf::BankData>& bank_store() {
    DW4_HOST_HEAP_SCOPE();
    static auto& store = *new HostStore<sndf::BankData>();
    return store;
}

HostStore<adx::File>& adx_store() {
    DW4_HOST_HEAP_SCOPE();
    static auto& store = *new HostStore<adx::File>();
    return store;
}

SourceKey resource_file(const MountedResources& resources, std::string_view logical_path) {
    SourceKey key;
    key.mount = resources.mount();
    if (resources.override_for(logical_path)) {
        key.kind = SourceKind::override_file;
        key.path = logical_path;
    } else if (const auto* record = resources.catalog().find(logical_path); record && record->location) {
        key.kind = SourceKind::archive;
        key.archive = record->location->archive_index;
        key.entry = record->location->entry_index;
    }
    return key;
}

SourceKey document_file(const IgbDocument* document) {
    const auto* const source = document_source(document);
    return source ? *source : SourceKey{};
}

sndf::BankRef acquire_bank(StoreClient client, const SourceKey& file, const ObjectView& sfp_data, bool common, const SoundManager& names, StoreError& error) {
    DW4_HOST_HEAP_SCOPE();
    const auto bytes = sfp_data.memory(4);
    SourceKey key = file;
    key.part = sfp_data.reference();
    key.use = common ? 1 : 0;
    key.instance = 0;
    StoreRoots named;
    names.store_roots(named);
    // (The bytes are compared: a mod's file may have changed since, and a document of a test or a tool has no source.)
    for (;; ++key.instance) {
        const auto known = bank_store().find(key);
        if (!known) break;
        if (std::ranges::find(named.banks, known.get()) == named.banks.end() && std::ranges::equal(known->bank->bytes(), bytes)) break;
    }
    return bank_store().acquire(
        client, key,
        [&] {
            auto made = std::make_unique<sndf::BankData>();
            made->bank = std::make_unique<sfp::Bank>(std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
            for (std::size_t i = 0; i < made->bank->sample_count(); ++i) {
                std::uint32_t loop = 0;
                made->pcm.push_back(made->bank->decode(i, &loop));
                made->loop_start.push_back(loop);
            }
            return made;
        },
        error);
}

adx::FileRef acquire_adx(StoreClient client, const MountedResources& resources, unsigned archive, unsigned entry, StoreError& error) {
    SourceKey key;
    key.kind = SourceKind::archive;
    key.mount = resources.mount();
    key.archive = archive;
    key.entry = entry;
    return adx_store().acquire(
        client, key,
        [&] {
            const auto& archives = resources.archives();
            if (archive >= archives.size()) throw std::runtime_error("no archive " + std::to_string(archive));
            auto file = std::make_unique<adx::File>();
            file->bytes = archives[archive].read(entry, 64u * 1024u * 1024u);
            static_cast<void>(adx::read_header(file->bytes)); // (what is no stream is not kept)
            return file;
        },
        error);
}

bool sound_stores_unsettled(StoreClient client) { return bank_store().unsettled(client) || adx_store().unsettled(client); }

bool sweep_sound_stores(StoreClient client, const StoreRoots& roots, SweepRule rule) {
    const auto before = [] {};
    const auto each = [](const auto& list) {
        return [&list](const auto& visit) {
            for (const auto* value : list) visit(value);
        };
    };
    const bool banks = bank_store().sweep(client, each(roots.banks), rule, before);
    const bool files = adx_store().sweep(client, each(roots.files), rule, before);
    return banks || files;
}

} // namespace dw4::engine
