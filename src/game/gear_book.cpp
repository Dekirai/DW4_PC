#include "gear_book.hpp"
#include "dw4/card_store.hpp"

#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace dw4::game::gear_book {
namespace {
constexpr std::uint32_t kSignature = 0x32475744; // DWG2, including reserve medals
bool legal(const Entry& e) {
    return engine::gear::valid(e.preset) && e.name.size() <= 32 && !e.name.empty() &&
           std::all_of(e.name.begin(), e.name.end(), [](unsigned char ch) { return ch >= 32 && ch < 127; }) &&
           e.name.find_first_not_of(' ') != std::string::npos;
}
void fields(engine::StateArchive& a, Entry& e) {
    std::uint32_t tag = kSignature;
    a.io(tag);
    if (tag != kSignature) throw std::runtime_error("Invalid gear preset");
    a.io(e.name);
    a.io(e.preset.character);
    a.io(e.preset.form);
    for (auto& ref : e.preset.pieces) {
        a.io(ref.word);
        a.io(ref.ordinal);
    }
}
} // namespace

std::filesystem::path file(const std::filesystem::path& root, const engine::gear::Player& p, int i) {
    if (root.empty() || i < 0 || i >= kCount || !p.unique || p.stats.species < 0 || p.stats.species >= engine::extra_forms::count) return {};
    return root / (std::to_string(p.unique) + "-" + std::to_string(p.stats.species) + "-" + std::to_string(i) + ".gear");
}

std::filesystem::path order_file(const std::filesystem::path& root, const engine::gear::Player& p) {
    auto path = file(root, p, 0);
    if (!path.empty()) path.replace_extension(".modorder");
    return path;
}

bool save_order(const std::filesystem::path& path, const engine::gear::ModOrder& order) {
    if (path.empty() || !engine::gear::valid_order(order)) return false;
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    return !ec && save::write_file_atomic(path, order, true);
}

engine::gear::ModOrder load_order(const std::filesystem::path& path) {
    using namespace engine::gear;
    if (path.empty()) return default_order;
    std::ifstream in(path, std::ios::binary);
    ModOrder order{};
    if (!in.read(reinterpret_cast<char*>(order.data()), order.size()) ||
        in.peek() != std::char_traits<char>::eof() || in.bad() || !valid_order(order)) return default_order;
    return order;
}

bool save(const std::filesystem::path& path, const Entry& entry) {
    if (path.empty() || !legal(entry)) return false;
    auto e = entry;
    std::vector<std::uint8_t> data;
    engine::StateArchive writer(data);
    fields(writer, e);
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    return !ec && save::write_file_atomic(path, data, true);
}

std::optional<Entry> load(const std::filesystem::path& path) {
    if (path.empty()) return std::nullopt;
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::array<std::uint8_t, 256> bytes{};
    in.read(reinterpret_cast<char*>(bytes.data()), bytes.size());
    if (!in.eof() || in.bad()) return std::nullopt;
    try {
        engine::StateArchive reader{std::span<const std::uint8_t>(bytes.data(), std::size_t(in.gcount()))};
        Entry result;
        fields(reader, result);
        if (reader.at_end() && legal(result)) return result;
    } catch (const std::exception&) {}
    return std::nullopt;
}

void archive(engine::StateArchive& a, History& history, std::uint32_t steps) {
    std::uint32_t count = std::uint32_t(history.size());
    a.io(count);
    if (count > kMaxActions) throw std::runtime_error("Too many equipment actions");
    if (a.reading()) history.resize(count);
    std::uint32_t previous = 0;
    for (auto& action : history) {
        a.io(action.after);
        a.io(action.slot);
        a.io(action.outfit.layout);
        a.io(action.outfit.medals);
        const auto invalid = [](int i) { return i < -1 || i >= int(engine::GameSystem::kFolderDevices); };
        if (!action.after || action.after < previous || action.after > steps || action.slot < 0 || action.slot >= 4 ||
            action.outfit.layout[0] < 0 || std::ranges::any_of(action.outfit.layout, invalid) ||
            std::ranges::any_of(action.outfit.medals, invalid))
            throw std::runtime_error("Invalid equipment action");
        previous = action.after;
    }
}
} // namespace dw4::game::gear_book
