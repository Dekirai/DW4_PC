#pragma once

// The sound's half of the host stores (docs/ROLLBACK_D2.md, dw4/host_store.hpp): the sfp banks with their decoded
// samples and the ADX stream files. One owner each on the host heap; the state (the bank list, the driver and its audio
// copy, the streams' decoders) names them. Main thread only.

#include "dw4/adx.hpp"
#include "dw4/engine/igb_view.hpp"
#include "dw4/engine/store_roots.hpp"
#include "dw4/host_store.hpp"
#include "dw4/resources.hpp"
#include "dw4/sndf.hpp"

#include <string_view>

namespace dw4::engine {

class SoundManager;

// Made at the first call, on the host heap, and never destroyed (EngineHome makes them before a session).
HostStore<sndf::BankData>& bank_store();
HostStore<adx::File>& adx_store();

// Where a file comes from: a mod's file by its path, else its place on the disc (kind none: neither, an unknown path).
SourceKey resource_file(const MountedResources& resources, std::string_view logical_path);
// The same for a document of the documents' store (kind none: a document of a test or a tool).
SourceKey document_file(const IgbDocument* document);

// The bank in a beCriSfpData of a document from `file`. The engine's stage bank and its common bank are never one
// object, and neither is a bank that something of `names` still sounds from and the one that is loaded now, however
// equal they are: the loops of the first are freed by its address (SoundManager::clear_stage). So the entry is the
// first with these bytes that `names` does not name. Empty with the reason in `error`: no bank.
sndf::BankRef acquire_bank(StoreClient client, const SourceKey& file, const ObjectView& sfp_data, bool common, const SoundManager& names, StoreError& error);
// A stream file of an AFS archive, whole. Every decoder reads the one object at its own place.
adx::FileRef acquire_adx(StoreClient client, const MountedResources& resources, unsigned archive, unsigned entry, StoreError& error);

// Something was acquired and not confirmed, or waits for a pin.
bool sound_stores_unsettled(StoreClient client);
// HostStore::sweep for both stores. (Nothing of the host points into a bank or a stream file: no listener runs.)
bool sweep_sound_stores(StoreClient client, const StoreRoots& roots, SweepRule rule);

} // namespace dw4::engine
