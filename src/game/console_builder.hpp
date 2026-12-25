#pragma once

// What the console F1 menu's page files share (docs/CONSOLE_MENU.md 5): the
// builder a page function adds its rows with. console_pages.cpp has the
// categories and their pages; a page with a file of its own (console_lexicon.cpp,
// console_results.cpp) gives its functions here.
#include "console_internal.hpp"
#include "menu_choices.hpp"

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace dw4::game::console {

struct Builder {
    State& st;
    HostView& view;
    F1Actions& a;
    Page& page;
    int infos = 0;

    Row& add(RowKind kind, const std::string& id, const std::string& label) {
        page.rows.emplace_back();
        Row& r = page.rows.back();
        r.kind = kind;
        r.id = id;
        r.label = label;
        // (A row's result line for a while: a saved state, a cloud answer.)
        if (!st.note_row.empty() && st.note_row == id && st.now < st.note_until) r.extra.push_back({st.note_tone, st.note_text});
        return r;
    }
    void section(const std::string& label) { add(RowKind::section, "section." + std::to_string(page.rows.size()), label); }
    Row& info(const std::string& text, InfoTone tone = InfoTone::dim) {
        Row& r = add(RowKind::info, "info." + std::to_string(infos++), text);
        r.tone = tone;
        return r;
    }
    void infos_of(const std::vector<InfoLine>& lines) {
        for (const auto& line : lines) info(line.text, line.tone);
    }
    Row& more(const std::string& id, const std::string& label, const std::string& text) {
        Row& r = add(RowKind::info, id, label);
        r.more = text;
        return r;
    }
    Row& toggle(const std::string& id, const std::string& label, bool on, std::function<void(bool)> set) {
        Row& r = add(RowKind::toggle, id, label);
        r.on = on;
        r.toggle = std::move(set);
        return r;
    }
    // A choice of labels (the current index; -1: none of them).
    Row& choice(const std::string& id, const std::string& label, std::vector<std::string> labels, int current, std::function<void(int)> pick) {
        Row& r = add(RowKind::choice, id, label);
        for (std::size_t i = 0; i < labels.size(); ++i) r.options.push_back({labels[i], double(i)});
        r.current = current;
        r.pick = std::move(pick);
        return r;
    }
    // A choice or stepper over values (a foreign current value among them).
    Row& values(RowKind kind, const std::string& id, const std::string& label, const std::vector<double>& list, double current,
                const std::function<std::string(double)>& name, std::function<void(double)> set) {
        Row& r = add(kind, id, label);
        const auto placed = menu::with_foreign(list, current);
        for (const double v : placed.values) r.options.push_back({name(v), v});
        r.current = int(placed.index);
        r.pick = [values = placed.values, set = std::move(set)](int i) { set(values[std::size_t(i)]); };
        return r;
    }
    Row& action(const std::string& id, const std::string& label, std::function<void()> run) {
        Row& r = add(RowKind::action, id, label);
        r.run = std::move(run);
        return r;
    }
    Row& link(const std::string& id, const std::string& label, const std::string& target, const std::string& desc = {}) {
        Row& r = add(RowKind::link, id, label);
        r.target = target;
        r.desc = desc;
        return r;
    }
    ops::Target ops() { return page_ops(view); }
};

inline std::shared_ptr<Confirm> confirm(const std::string& title, const std::string& text, std::vector<std::string> buttons,
                                        std::vector<std::function<void()>> actions, int focus, int danger = -1) {
    auto c = std::make_shared<Confirm>();
    c->title = title;
    c->text = text;
    c->buttons = std::move(buttons);
    c->actions = std::move(actions);
    c->focus = focus;
    c->danger = danger;
    return c;
}

inline void note(State& st, const std::string& row, const std::string& text, InfoTone tone, double seconds = 6.0) {
    st.note_row = row;
    st.note_text = text;
    st.note_tone = tone;
    st.note_until = st.now + seconds;
}

// ---- console_lexicon.cpp: the category "lexicon"
// `sub`: "" the list, "kind.NN" an entry.
void lexicon_page(Builder& b, const std::string& sub);
std::string lexicon_title(const std::string& sub);

// ---- console_results.cpp: achievements > results
// `sub`: "" the list, "run.N" the table of the result with the serial N.
void results_page(Builder& b, const std::string& sub);
bool is_results_page(const std::string& id); // "results" or "run.N"
std::string results_title(const std::string& id);

} // namespace dw4::game::console
