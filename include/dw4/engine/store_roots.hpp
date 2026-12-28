#pragma once

// What one engine's state names in the host stores (docs/ROLLBACK_D2.md): filled outside every entry, for a sweep
// (dw4/host_store.hpp). Host memory.

#include <vector>

namespace dw4 {
class IgbDocument;
namespace sndf {
struct BankData;
}
namespace adx {
struct File;
}
} // namespace dw4

namespace dw4::engine {

struct StoreRoots {
    std::vector<const IgbDocument*> documents;
    std::vector<const sndf::BankData*> banks;
    std::vector<const adx::File*> files;
    bool sound_settled = true; // false: something still sounds that names a bank outside the bank list
};

} // namespace dw4::engine
