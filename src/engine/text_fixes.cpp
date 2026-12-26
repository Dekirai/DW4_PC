#include "dw4/engine/text_fixes.hpp"

#include "dw4/engine/managers.hpp"
#include "dw4/engine/weapon_fusion.hpp"

#include <algorithm>
#include <set>

namespace dw4::engine {
namespace {

std::u16string_view first_line(std::u16string_view text) { return text.substr(0, text.find_first_of(u"\r\n")); }

// (Letters beyond ASCII too: a translation's words.)
bool letter(char16_t c) { return (c >= u'A' && c <= u'Z') || (c >= u'a' && c <= u'z') || c >= 0xC0; }

} // namespace

int described_skill(std::u16string_view description) {
    const auto line = first_line(description);
    for (int skill = 0; skill < 9; ++skill) {
        std::u16string named = u"Skill ";
        for (const char* c = weapon_skill_name(skill); *c; ++c) named.push_back(char16_t(*c));
        if (line.find(named + u" Skill") != std::u16string_view::npos) return skill;
    }
    return -1;
}

bool fix_full_folder(std::u16string& text) {
    constexpr std::u16string_view slip = u"older if full.";
    const auto at = text.find(slip);
    if (at == std::u16string::npos) return false;
    text[at + slip.find(u"if") + 1] = u's';
    return true;
}

bool fix_your_folder(std::u16string& text) {
    constexpr std::u16string_view slip = u"You're Device Folder is full";
    const auto at = text.find(slip);
    if (at == std::u16string::npos) return false;
    text.replace(at, slip.find(u' '), u"Your");
    return true;
}

bool swap_skill_word(std::u16string& text, std::u16string_view named, std::u16string_view asked) {
    if (named.empty() || asked.empty() || named == asked) return false;
    const auto line = first_line(text);
    const auto word = [&](std::u16string_view wanted, std::size_t from) {
        for (auto at = line.find(wanted, from); at != std::u16string_view::npos; at = line.find(wanted, at + 1)) {
            const auto end = at + wanted.size();
            if ((at == 0 || !letter(line[at - 1])) && (end == line.size() || !letter(line[end]))) return at;
        }
        return std::u16string_view::npos;
    };
    const auto at = word(named, 0);
    if (at == std::u16string_view::npos || word(named, at + named.size()) != std::u16string_view::npos || word(asked, 0) != std::u16string_view::npos)
        return false;
    text.replace(at, named.size(), asked);
    return true;
}

std::optional<int> WeaponSkillTexts::asked(const DatabaseManager& db, std::u16string_view description) {
    if (described_skill(description) < 0) return std::nullopt;
    if (!read_) {
        const auto texts = db.texts("weapon", "TXT");
        if (texts.empty()) return std::nullopt; // (not loaded yet)
        read_ = true;
        std::set<std::u16string> two; // weapons of two skills share it: left alone
        for (int row = 0; row < int(texts.size()); ++row) {
            const auto text = decode_game_text(texts[std::size_t(row)]);
            const auto skill = db.number("weapon", row, "SKILL");
            if (text.empty() || !skill || *skill < 0 || *skill > 8) continue;
            const auto [known, added] = asked_.try_emplace(text, *skill);
            if (!added && known->second != *skill) two.insert(text);
        }
        for (const auto& text : two) asked_.erase(text);
        std::erase_if(asked_, [](const auto& entry) { return described_skill(entry.first) == entry.second; });
    }
    auto found = asked_.find(description);
    // The windows put the weapon's number of Mods behind its text.
    if (found == asked_.end() && !description.empty() && description.back() >= u'0' && description.back() <= u'9')
        found = asked_.find(description.substr(0, description.size() - 1));
    return found == asked_.end() ? std::nullopt : std::optional(found->second);
}

} // namespace dw4::engine
