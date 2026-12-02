#pragma once

// Translation tools (docs/L10N.md 5): the English corpus exported for
// translators with the box each text is shown in, the lint that checks a
// translated game.tsv with the engine's own font metrics and layout
// (engine::layout_text, engine::make_display_font), and the converter that
// writes a full catalog in the shipped form (no English text). Development
// tools: the corpus and the full catalogs are derived from the game and stay
// local; only the shipped form of the project's own fan translation is
// committed (data/lang/<code>/game.tsv).
#include "dw4/engine/managers.hpp"
#include "dw4/i18n/game_text.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace dw4::l10n {

// A kind of text line a string is shown in: a pack line ("TALKFONT01/font00",
// one per layer and line name over all stages) or a database / card column
// ("db:weapon:TXT", "db:card:NAME").
struct Box {
    std::string key;
    std::string style = "NORMAL"; // the font: NORMAL or MINIMUM
    int align = 0;                // 0 left, 1 right, 2 centre (beFontInfoData [9])
    float field_width = 0;        // beFontInfoData [7] (0: not a pack line); not a hard limit, English passes it too
    // The budget: the widest line (or the field where that is wider) and the
    // most lines an English text shown in this box has, measured with the
    // engine's layout (compute_budgets).
    float max_width = 0;
    int max_lines = 0;
};

// One unique English text with where it is shown.
struct SourceText {
    std::u16string english;  // decoded (game code points)
    std::string text_class;  // dialog, ui_status, memcard, speaker, special, db_name, db_txt, db_explanation, card
    std::string where;       // its first id: "<stage>/<mswkName>" or "db:<table>:<row>:<column>"
    std::vector<std::string> boxes;
    int copies = 0;
};

struct Corpus {
    std::map<std::string, Box> boxes;
    std::vector<SourceText> texts;
};

// The two game fonts as translations are laid out (display fonts).
struct Fonts {
    const engine::FontImage* normal = nullptr;
    const engine::FontImage* minimum = nullptr;
    const engine::FontImage* of(std::string_view style) const { return style == "MINIMUM" ? minimum : normal; }
    // How wide a font's text is against NORMAL (MINIMUM is NORMAL x 0.66).
    float scale(std::string_view style) const;
};

// Every line's width (its right edge, after the squeeze) as the engine lays
// the text out in that font.
std::vector<float> measure(const engine::FontImage& font, std::u16string_view text, float squeeze = 1.0f);
// The lines a box shows of measured widths: up to the last one with
// something on it (a trailing line break adds none; at least 1).
int visible_lines(const std::vector<float>& widths);
// The text as far as it shows ink: for a left-aligned box (align 0) every
// line's trailing spaces are dropped (they move nothing); centred and
// right-aligned text keeps them. Budgets and the lint measure this.
std::u16string ink_text(std::u16string_view text, int align);

// How the lint's wrap suggestion may move a text's own line breaks when
// keeping them gives too many lines: free (the whole text as one
// paragraph), keep_header (the first line stays, the rest is one
// paragraph: an MP technique's "MP 8 Heal Skill Up"), keep_lines (never:
// equipment and chip texts, one fact per line). By the text's class and
// boxes (a source row's columns).
enum class WrapMode : std::uint8_t { free, keep_header, keep_lines };
WrapMode wrap_mode(std::string_view text_class, std::string_view boxes);

// The research inventory (work/l10n_research/text: usa_pack_text_widths.tsv,
// out/lines.tsv, usa_db_text.tsv, aus_card_text.tsv) as a corpus; the dev
// test stage stag0000 and texts without a letter are left out.
Corpus read_research(const std::filesystem::path& folder, std::vector<std::string>& problems);
// Each box's budget from the English texts shown in it.
void compute_budgets(Corpus& corpus, const Fonts& fonts);
// SHA-256 over the unique English texts (token form, sorted, one per line):
// the English corpus a catalog was made for (language.ini revision).
std::string corpus_revision(const Corpus& corpus);

// The translator's file (also a valid game.tsv: the translation column is
// empty): one row per unique English text, its strictest box's metrics.
//   id  english  translation  flags  class  where  boxes  font  max_width  max_lines  align  field_width  copies
std::string write_source_tsv(const Corpus& corpus, const Fonts& fonts);

// What the lint knows of each English text (a row of the source file).
struct SourceRow {
    std::string text_class, where, boxes, font = "NORMAL";
    float max_width = 0;
    int max_lines = 0;
    int align = 0;
    float field_width = 0;
};
struct SourceTable {
    std::map<std::u16string, SourceRow> rows;
    std::string revision;
};
SourceTable read_source_tsv(std::string_view text, std::vector<std::string>& problems);

// The lint's verdict on one row of a translated game.tsv.
enum class Verdict : std::uint8_t {
    ok,            // fits as it is
    squeezed,      // fits with its squeeze flag (0.90..0.99, the last resort)
    needs_squeeze, // fits only squeezed and has no (or too weak a) squeeze flag: an error
    error,         // does not fit, broken tokens, a glyph the font lacks, too many lines ...
    warning,       // shown, but worth a look (numbers changed, a ':' ending lost, other edge {BR}s, an id row
                   // without a content row, not in the corpus)
};
const char* verdict_name(Verdict verdict);
struct LintRow {
    std::size_t line = 0;    // in the translated game.tsv
    Verdict verdict = Verdict::ok;
    std::string english;     // token form
    std::string text;        // token form
    std::string detail;
    // A greedy rewrap that fits (token form), if one does: the translation's
    // edges (leading / trailing spaces and {BR}s) and own line breaks kept,
    // else as its WrapMode allows (the whole text as one paragraph, the
    // heading line kept, or none).
    std::string suggestion;
    float widest = 0;        // the widest line against the budget (1 = exactly full)
    float squeeze = 0;       // needs_squeeze: the squeeze flag that makes it fit (0.90 .. 0.99)
};
struct LintReport {
    std::vector<LintRow> rows;
    std::size_t ok = 0, squeezed = 0, needs_squeeze = 0, errors = 0, warnings = 0, untranslated = 0, not_in_corpus = 0;
    std::size_t corpus = 0;  // English texts in the source
    std::size_t translated = 0; // source texts the catalog translates
    std::string revision_note;
    bool failed() const { return errors || needs_squeeze; }
};
LintReport lint(const SourceTable& source, std::string_view catalog_tsv, const Fonts& fonts);
// The report as text: one line per row (all rows, or only those that are
// not ok) and the summary.
std::string format_report(const LintReport& report, bool all_rows);
// The catalog with every suggested wrap put into its translation column
// (dw4_l10n wrap): the rows the lint found too wide or too long and could
// wrap; every other line stays as it is. applied: how many rows changed.
std::string apply_wraps(std::string_view catalog_tsv, const LintReport& report, std::size_t* applied = nullptr);

// The shipped form of a catalog (docs/L10N.md 2, dw4/i18n/game_text.hpp):
// the release's lang/<code>/game.tsv has no English text, english_hash
// stands in its place. expand_shipped puts the source's English text back
// for every hash (line for line, so the lint's line numbers and wrap's
// edits fit the shipped file); a hash the source does not know (a text the
// port composes, a stale row) gets the stand-in "(not in the corpus HASH)"
// with the translation's own button / icon tokens and START words, so only
// the checks that need no English text apply (the lint lists it as not in
// the corpus; the engine checks the rest against the shown text).
std::string expand_shipped(std::string_view catalog_tsv, const SourceTable& source, std::size_t* unknown = nullptr);

// A glossary rule (dw4_l10n ship --glossary; tools/l10n/ps2_pal_import.py's
// format: a Python regular expression, a tab, its replacement). ship applies
// a rule only when it swaps one single term for another: the pattern is a
// literal without spaces, at most anchored by ^ or \b in front and $ or \b
// behind, the replacement a literal without spaces or group references.
struct GlossaryRule {
    std::string pattern, replacement;
    bool single_term = false;
    std::string why; // why a rule is not a single term
    std::u16string term, official;
    bool at_start = false, word_start = false, at_end = false, word_end = false;
};
std::vector<GlossaryRule> read_glossary(std::string_view text, std::vector<std::string>& problems);
// The rule applied to a translation in the token form (every match, left
// to right, as Python's re.sub); count: how many.
std::string apply_glossary_rule(const GlossaryRule& rule, std::string_view text, std::size_t* count = nullptr);

// dw4_l10n ship: the shipped game.tsv from a translator's full one. Only
// what the engine would show is written: every accepted row as id,
// english_hash, translation (token form), flags (squeeze=); no English text,
// no notes, no comments of the full file. Single-term glossary rules are
// applied to the translations first (source and fonts needed: the changes
// are linted); a change the lint finds too wide or too long while the fan
// wording fits takes the squeeze flag the lint names (0.90 at least: the
// lines stay), else the lint's wrap suggestion, else it is undone, and so is
// one the engine would reject. The result is read back and must resolve
// every row exactly as the full file does.
struct ShipOptions {
    std::string title = "DW4_PC fan translation"; // the first line (a comment)
    std::vector<GlossaryRule> glossary;
    const SourceTable* source = nullptr; // with fonts: the glossary changes are linted
    const Fonts* fonts = nullptr;
};
struct ShipResult {
    bool ok = false;
    std::string error;
    std::string text;                 // the shipped game.tsv
    std::string revision;
    std::size_t rows = 0;             // catalog rows read
    std::size_t written = 0;          // entries written
    std::size_t rejected = 0;         // rows the engine rejects (not written: their texts stay English)
    std::size_t skipped = 0;          // untranslated, fuzzy or repeated rows (not written)
    std::size_t glossary_rows = 0;    // translations the glossary changed
    std::size_t glossary_rewrapped = 0; // of them wrapped again to fit (the lint's suggestion)
    std::size_t glossary_squeezed = 0;  // of them given the lint's squeeze flag (no wrap fits)
    std::size_t glossary_undone = 0;  // of them undone (rejected, or not fitting where the fan wording fits)
    std::vector<std::string> notes;   // per rule: applied or why not, its matches; the undone rows' lines
};
ShipResult ship_catalog(std::string_view full_tsv, const ShipOptions& options);

} // namespace dw4::l10n
