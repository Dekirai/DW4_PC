# The PAL PlayStation 2 release as a source of the official German text

The European PlayStation 2 release (SLES-53405, languages English, German,
Spanish and Italian) carries the official German translation of the game. This
document describes its data formats and how its text lines up with the port's
catalog ([L10N.md](L10N.md)), so an importer can build a German `game.tsv` from a
player's own PS2 disc image. From 0.2.3 the game does that itself: F1 >
Settings > Language > *Import from a PS2 PAL disc...* reads the player's image
and adds "Deutsch (PAL)", "Español (PAL)" and "Italiano (PAL)" (section 8).

Everything derived from the disc (member lists, text tables, aligned catalogs,
pictures) stays on the owner's machine under the ignored `work/l10n_ps2/` and
is never committed, packaged or quoted here; so does what the game's import
writes (`data/lang/` of the player's own game folder). The repository holds
only the import's map, `data/lang/pal_map.tsv`: places on the disc, edits as
positions and hashes, no text of the disc (section 8). The disc image itself
is only ever read in place.

## 1. Disc and containers

The image is plain ISO 9660 (2,048-byte sectors). Its root:

| File | Size | Content |
| --- | ---: | --- |
| `SYSTEM.CNF` | 56 | the boot entry naming the executable |
| `SLES_534.05` | 4,545,328 | the EE executable (ELF) |
| `MODULES/*.IRX`, `IOPRP280.IMG` | | IOP modules (ADX streaming, file I/O, pads, memory card) |
| `CDVD.FIC` | 30 | a text list of the three game files: `ndmw.igb`, `area.afs`, `ndmw.afs` (CR LF) |
| `NDMW.IGB` | 107,934 | the resource catalog, the same role as the GC `ndmw.igb` |
| `AREA.AFS` | 502,640,640 | CRI AFS archive |
| `NDMW.AFS` | 727,052,288 | CRI AFS archive |
| `OUTER.DAT` | 204,800,000 | zero filler (every byte 0): it pushes the archives towards the disc's outer edge |

### AFS

Little-endian: `"AFS\0"`, the entry count `n`, `n` pairs (offset, size), then
one more pair (offset, size) pointing at the name table. Payloads start on
2,048-byte boundaries. The name table has 48 bytes per entry: a 32-byte name, six
16-bit date fields and a 32-bit word (a copy of a table word, not the size).
The names are four-character stubs (`soun`, `stag`, `AEU_` ...): they do not
identify members, the catalog does. No member is compressed: every member is a
whole IGB (cookie `0xFADA` little-endian at `0x28`, version 6), an ADX stream or
an MPEG program stream.

| Archive | PS2 entries | GC entries | Kinds |
| --- | ---: | ---: | --- |
| `NDMW.AFS` | 972 | 973 | 893 IGB + 79 ADX (GC 894 + 79) |
| `AREA.AFS` | 1,382 | 1,382 | 1,379 IGB + 3 MPEG-PS movies (the same split) |

The PS2 `NDMW.AFS` lacks GC entry 833 (a stage IGB); the PS2 entries from 833 on
sit one index lower. Indices are therefore never mapped across platforms by
number: the catalog maps logical paths to `[archive.entry]` on each disc. About
two thirds of the `NDMW.AFS` members have the same size at the same index; the
stage and language packs differ in size (their images and text differ).

### IGB documents

`NDMW.IGB` and every IGB member use the same little-endian version-6 Alchemy
layout as the GameCube data. The port's readers take them unchanged:
`MountedResources::open` on a folder holding `NDMW.IGB`, `NDMW.AFS` and
`AREA.AFS` (the file system's case-insensitivity covers the upper-case names),
`read_igb_document`, the package descriptors, `ObjectView` on `beFontInfo`,
`beUnicodeObj` and `beDBManagerInfo`, `list_igb_textures` and
`decode_igb_texture`. Checked: every language pack and stage package parses;
1,789 of the 1,791 images of the PS2 `usa_pack.igb` files decode to the same
RGBA as on the GameCube; 7,283 of the 7,300 Lua chunks are byte-identical to the
GameCube's.

The executable holds no player text (no English or German words in ASCII or
UTF-16 besides engine symbols); the language is chosen at run time from the
packs (the `beCountry` object and the boot Lua's prefix table,
[LOCALIZATION.md](LOCALIZATION.md)).

## 2. Where the language data lives

As on the GameCube, every stage has `separate/<prefix>_pack.igb` for `usa`,
`eng`, `fra`, `ger`, `ita`, `spn` and `jpn` (94 of them with text), plus the
`aus` / `aeu` / `ajp` packs of `stagis11` and the `aus` pack of `stagis20` (the staff roll's form renders,
read by `--export-web`). A pack holds the stage's text objects,
a copy of the database tables and the stage's HUD pictures. The Lua
scripts live in the stage packages, are the same for every language and refer
to text by object index only.

| Variant | Text objects | Objects that differ from the PS2 `eng` pack | Language |
| --- | ---: | ---: | --- |
| `eng` | 15,120 | 0 | English (the PAL English) |
| `usa` | 15,120 | 262 | English (memory card wording) |
| `fra` | 15,120 | 358 | English: 258 of the 358 equal `usa`, the rest are memory card texts; no French translation |
| `ger` | 15,120 | 14,394 | German |
| `ita` | 15,120 | 14,673 | Italian |
| `spn` | 15,120 | 14,609 | Spanish |
| `jpn` | 15,120 | 14,781 | Japanese |

On the GameCube disc the `eng`, `fra`, `ger`, `ita` and `spn` packs are English
copies with the Japanese database; on the PS2 disc `eng`, `ger`, `ita` and `spn`
carry their own database display columns (NAME, TXT, EXPLANATION of `abChip`,
`armor1`, `armor2`, `conItem`, `impItem`, `insItem`, `pcTech`, `shinka`,
`weapon`, `wazaPanel`), translated like the text. The card table (`stagis11`'s
`aus` / `aeu` / `ajp` packs) has no German variant: card names are Digimon names
and stay as they are.

Text objects have the GameCube's names (`mswk<number>`, `mswkPRG...`,
`mswkNPC...`, `mswkMem...`) and list positions: 14,816 of the 15,132 GameCube
objects have the same name at the same (stage, font info, list index) on the
PS2; the other 316 are memory card texts (`stagis08`, `stagis10`, `stagis12`,
`stagis13`) that the PS2 renamed (304) or dropped (12). All 20,219 line
definitions the two discs share (layer, line, field width, spacing, alignment,
style) are identical in the `usa`, `eng` and `ger` packs: the PAL German was
fitted into the GameCube's boxes.

### Pictures

The PS2 `ger_pack.igb` differs from `eng_pack.igb` in four images (by decoded
RGBA): `stmojipnl01.png` (the status panel labels; not the same image as the
GameCube `ger_pack`'s), `moji.png` (the small level / HP / MP labels),
`stcngmoji.png` (the travel dialog's two choices) and `mojips.png` (title
menu and copyright; one pack, `stagis10`). `bit.png` is the English one (the
GameCube `ger_pack` has its own). Italian and Spanish swap five and eight
pictures the same way. The texture decoder returns these images bottom row
first, as it does the GameCube's.

## 3. Text encoding

### Pack text

A `beUnicodeObj` buffer (slot 3, under its slot-2 name) is UTF-16LE,
NUL-terminated, as on the GameCube. Line breaks are CR LF only (no lone CR or
LF, no other control code); there are no colour or name codes. Button and icon
glyphs use the GameCube's code points, so the catalog's tokens
([L10N.md](L10N.md) `game.tsv`) apply unchanged, and `あ` U+3042 is the slash
cell in the English and German packs (the Italian and Spanish packs write
their slash as `・` U+30FB).

**Glyph slots for accented letters.** The PS2 font (`bectext.igb`, `NDMW.AFS`
entry 79, `beFontImage` NORMAL and MINIMUM with 428 entries each, GameCube 484)
has no Latin-1 code points. Its accented letters sit in 56 kanji cells: the
kanji whose Shift-JIS codes are `0x88A2`..`0x88D9`, the range the game's SJIS
table (`src/engine/ui.cpp`) maps to Latin-1. A PAL text writes such a letter as
the kanji's Unicode code point. Decoding: encode the character in Shift-JIS
(cp932); if its code lies in `0x88A2`..`0x88D9`, the game table's letter for
that code is the letter drawn. The German packs use:

| Code point | SJIS | Letter |
| --- | --- | --- |
| U+6893 | 88B2 | ä |
| U+88B7 | 88BF | ö |
| U+6309 | 88C2 | ü |
| U+6328 | 88A5 | Ä |
| U+60AA | 88AB | Ö |
| U+6E25 | 88AD | Ü |
| U+65ED | 88AE | ß |
| U+65A1, U+8466, U+6905 | 88B4, 88AF, 88D6 | è, à, ° (loan words, one angle) |

(U+88B7 equals a GameCube font code numerically, but there it is the SJIS code
`0x88B7`, a different letter: decode by the rule, never by value.) Spanish uses
the same mechanism for ¡ ¿ á é í ó ú ü ñ Ñ É Ó Ú, Italian for à è é ì ò ù È ê.

**Platform terms.** Some kana cells of the PS2 font draw whole PlayStation 2
terms (the memory card's name, its slot, the console reset wording): `や`,
`コ`, `テ`, `う`, `け`, `さ`, `に` in English, `ん`, `セ`, `う`, `け` in German.
They occur only in memory card texts and mean nothing on the GameCube font,
which draws real kana there.

### Database text

The display cells are Shift-JIS bytes decoded with the same game table as on
the GameCube; the PAL letters are the codes `0x88A2`..`0x88D9` themselves. No
PS2 cell uses a code outside the table.

## 4. Alignment with the catalog

The catalog's key is its English text (token form); its sources are the GameCube
`usa_pack` objects (`<stage>/<mswkName>`), the database cells
(`db:<table>:<row>:<column>`) and the card names. For each catalog text:

1. Every GameCube source of that text is looked up on the PS2: the `eng` object
   with the same stage and name (or, for a renamed object, the one at the same
   stage, font info and list index), or the `eng` database cell with the same
   table, row and column.
2. The PS2 English found there (glyph slots decoded, then token-encoded with the
   port's `encode_tokens` rules) is compared with the catalog text: **exact**;
   **normalized** (equal after mapping ’ ‘ “ ” … and the ideographic space,
   turning line breaks into spaces and collapsing white space); **loose**
   (equal in letters and digits, ignoring case and punctuation); **elsewhere**
   (no source exists on the PS2, but the same text does under another name);
   **fuzzy** (a source exists, its text differs, `difflib` ratio of the
   normalized forms at least 0.75); **other text** (a source exists, ratio
   below 0.75); **none**.
3. The German is the `ger` text at the matched PS2 objects or cells. When the
   matched objects carry different German texts, the most frequent one is
   taken and the text is counted as having variants.

Results for the GameCube corpus (revision `44d775ae...`, 4,512 texts):

| PS2 English counterpart | Texts | Classes |
| --- | ---: | --- |
| exact | 4,378 | all classes |
| normalized / loose / elsewhere | 3 / 2 / 6 | dialogue and memory card |
| fuzzy | 66 | 28 dialogue (PS2 adds "button" / "stick" after button glyphs), 30 database TXT (PS2 rewordings, e.g. a skill name, five technique descriptions), 8 memory card |
| other text | 54 | memory card only (PS2 terminology) |
| none | 3 | memory card |

| German | Texts |
| --- | ---: |
| translated | 4,375 |
| the same as English (names of Digimon, places, a few labels) | 110 |
| none (24 card names, 3 memory card texts) | 27 |
| with different German texts at different sources | 58 (28 status / UI, 23 database TXT, 5 memory card, 2 dialogue) |

Comparing the two Englishes object by object (outside `stag0000`): 14,446
GameCube objects have the same text on the PS2, 49 differ in wording (31 of
them the "button" / "stick" additions, the rest memory card texts and a few
corrections), 9 in white space or line breaks only, 1 in punctuation; 316 have no
object of that name on the PS2. Of 1,396 database display cells 1,366 are equal
and 30 reworded. The PS2 has 122 English texts with no counterpart in the
catalog (63 memory card, 30 reworded database texts, 29 reworded dialogue).

A spot check of 30 random aligned rows (and of the fuzzy rows) found every
German text to be the PAL text at that object. The PAL German has a few errors
of its own: other numbers or floor names than the English, an item's rank
letter copied from the line before, two shop prompts that ask to sell instead
of buy and a Yes option that reads as No. Alignment cannot see meaning: the
importer checks numbers, rank letters and tokens, lists every text with
several translations, and takes a local list of overrides (section 7).

## 5. What the German PS2 data needs from the port

* **Characters.** After the slot decoding every German character is in the
  GameCube font: ä ö ü Ä Ö Ü ß è à °, the Greek rank letters, arrows, ∞ and the
  tokens. The PAL German uses no „ “ ‚ ‘ – —; the port's composed cells are not
  needed for it. The slash stays the `あ` cell (`/` in the token form).
* **Control codes.** CR LF and the button / icon glyphs only. One dialogue text
  of the PAL German lost its START glyph, and a few texts carry other button or
  icon glyphs than the English; the lint rejects those (below), so the importer
  must leave them to the fan catalog.
* **Memory card texts.** Most PAL memory card texts describe the PS2 card and
  use the platform term cells; 37 German texts contain such cells. They do not
  fit the GameCube's memory card flow. The others (options, difficulty,
  Digimon creation and naming, the save and quit questions) have the
  GameCube's English at their own object: the importer takes a memory card
  text only there (exact or normalized, no platform cells, not blank), the
  fan catalog keeps the rest.
* **Line widths.** The PAL layouts are the GameCube boxes. The PS2 NORMAL font
  has the GameCube's advances (ASCII median ratio 1.000); its MINIMUM font has
  metrics of its own, a median 4 % wider than the GameCube's MINIMUM (0.66 x
  NORMAL). `dw4_l10n lint` with the port's budgets on the aligned German
  (4,485 rows): 4,288 OK, 95 fit only with a squeeze (56 database names, 24
  database TXT, 7 Digivolution texts, 8 others), 42 errors (21 wider than a
  squeeze can absorb, 13 too many lines (10 memory card, 3 dialogue), 8 other
  glyphs than the English)
  and 59 warnings (31 numbers differ, 25 other leading or trailing line breaks).
  The German has more line breaks than the English in 742 texts and fewer in
  107; the dialogue boxes absorb nearly all of them. 43 of the 61 database
  names flagged are wider than the item lists' field with the PS2's own font
  too: the PAL original draws them past the field.
* **Several German texts for one English text** (58): `<stage>/<mswkName>` id
  rows keep the per-place German for pack texts (with the most frequent one as
  the content row); a database text has one translation for all cells.
* **Pictures.** Beyond the GameCube `ger_pack`'s two pictures the PS2 disc has
  German versions of the travel dialog (the port renders it from the catalog
  today), the level / HP / MP labels, its own status panel labels and the
  title menu (PS2-specific). Using them needs a picture source that reads the
  PS2 disc (`textures.tsv` sources read the player's GameCube disc only).

## 6. Local files and method

The work was done read-only on the image: Python reads the ISO directory and the
AFS tables by offset; for the IGB objects the three game files were extracted
into an ignored folder, read with the port's readers (research probes that
list `beFontInfo` strings, line definitions, database cells, font metrics and
image hashes) and deleted afterwards. Kept under `work/l10n_ps2/` (local):
member lists of both discs, the PS2 text, line, font, image and database
tables, the alignment table, an aligned German catalog in `game.tsv` form and
its lint report.

## 7. The importer: `tools/l10n/ps2_pal_import.py`

A player who owns the PAL PS2 disc builds the German catalog from their own
image; the repository holds only the tool:

    python -I tools/l10n/ps2_pal_import.py --iso <the PS2 image> --data <extracted GC disc> \
        --source work/l10n/source/game_en.tsv --lang de --fan data/lang/de/game.tsv \
        --out work/l10n_ps2/out/de/game.tsv --report work/l10n_ps2/out/de_report.txt \
        --l10n-tool build/Game/dw4_l10n.exe [--overrides local/l10n/ps2_overrides_de.tsv] \
        [--glossary local/l10n/ps2_glossary_de.tsv] [--ship-out FILE] [--language-ini "Deutsch (PAL-Übersetzung)"] \
        [--accept-reworded] [--low-priority]

(Players do not need it: the game's own import, section 8, gives the same
catalog from the map. The tool is the map's source and its check.)

* **Inputs.** `--iso` is read in place (sections 1 to 3: the ISO 9660 root,
  the AFS tables, the IGB documents by offset; nothing is extracted or written
  next to it). `--data` is the extracted GameCube disc every l10n tool takes:
  its `usa_pack` objects and database cells are the catalog texts' sources.
  `--source` is the export (`dw4_l10n export`, [L10N.md](L10N.md) section 5).
  `--fan` is the catalog to keep where the disc has no usable text: the
  shipped fan translation (`data/lang/de/game.tsv`, its rows get their
  English text back from the export by hash; a row whose hash the export
  lacks goes into the shipped output only, as it stands) or a translator's
  full catalog kept as a file of its own (`game_fan.tsv`, `game.tsv`
  written beside it). Standard library only; `--low-priority` runs it and `dw4_l10n` at
  idle priority. The whole run takes seconds.
* **Refused inputs** (exit 1 with a message, nothing written): an image whose
  language packs are English copies (more than half of the pack texts equal
  the `eng` pack's: the GameCube disc, section 2, and presumably the US PS2
  disc); a `--data` folder without most of the sources the export names (no
  `usa_pack` texts, another disc); `--fan` naming the `--out` file, or a
  `--fan` file this tool wrote (rows noted `ps2 ...`): a second run on its own
  output would lose the fan rows of every text the disc covers; a damaged
  container (ISO 9660, AFS or IGB records outside their data).
* **Matching** (section 4): per catalog text, the PS2 `eng` text at its
  sources: exact, normalized, loose (letters and digits, accents ignored),
  elsewhere, **platform wording** (the PS2 only added "button" / "buttons" /
  "stick" / "the" after a button glyph) or **minor wording** (the PS2 only
  exchanged an article or "when" / "as"): the translation says the same. The
  translation is the language pack's text at the matched places (a text of
  blanks only does not count); several different ones give the content row
  (the most frequent; a tie keeps the export's first place) plus
  `<stage>/<mswkName>` id rows for the places with another one (pack strings
  only: a database text has one translation). A memory card text is matched
  only exactly (or normalized) at its own object.
* **Checks of the official text** (a variant that fails is dropped, a text
  with none left goes to the fan row): kana or kanji cells left after the
  glyph-slot decoding (platform terms: the whole text), a lost closing `:`
  (the game appends a value), other button / icon tokens than the English
  (same ones, same order: the engine would reject the row), other numbers
  than the English (digits outside tokens; thousands separators and leading
  zeros ignored; a number written out on one side, "five" / "5", "zehn" /
  "10", counts as the same), other Greek rank letters (α to ε).
* **Overrides** (`--overrides`, a local file: it holds game text): one line
  per English text (token form, trailing spaces kept), a tab, then `fan` (the
  fan row), `official` (the official text although its numbers or Greek
  letters differ: the same statement in other digits) or
  `place:<stage>/<mswkName>` (the official text at that GameCube object, for
  every place of the text: settles a text whose variants differ in meaning).
  `#` starts a comment. Overrides that name no export text or point at no text
  are listed in the report.
* **Glossary** (`--glossary`, a local file): one Python regular expression, a
  tab and its replacement per line, applied in order to the fan rows that
  stand in for official texts (not to card names, not to fan rows outside the
  export), so the fan rows use the PAL German's terms in lists that mix both
  (a skill's name, equipment line labels, LP for HP). The lint checks the
  result like an official row (a squeeze flag where it asks for one, the fan
  row as written where it rejects it).
* **Left to the fan catalog** (English where it has no row): memory card texts
  whose PS2 English differs (the PAL ones describe the PS2 card), card names
  (not translated on the disc), texts the PS2 **reworded** (fuzzy;
  `--accept-reworded` takes them anyway), texts with no counterpart or
  another text at their place, texts whose official text fails the checks or
  the lint. A string is never mixed: it is the official text or the fan row
  as a whole. Fan rows for texts outside the export stay.
* **Codes.** Glyph slots become their letters, CR LF `{BR}`, the button and
  icon glyphs their tokens, `あ` / `い` `/` / `;` (the Italian and Spanish packs'
  slash cell `・` too), database bytes go through the game's Shift-JIS table.
* **Layout** (with `--l10n-tool`): `dw4_l10n wrap` then `lint --all`, repeated
  until nothing changes. A wrap is taken for an official text (or a glossary
  fan row) only when it moves line breaks and nothing else: a word the text
  hyphenates at a line break stays joined to the next word ("Haus-{BR}tür"
  never becomes "Haus- tür", "Level-{BR}2" never "Level- 2"), blank lines and
  leading / trailing breaks stay. A text that fits only with a squeeze gets
  the lint's `squeeze=` flag; an error (too wide, too many lines, a missing
  glyph) moves the content row to the next official variant or to the fan
  row, and drops an id row. The wording is never edited. The final lint report
  is written beside the report (`--lint-report`). **Exit status** 1 when the
  final lint does not pass or the passes do not settle; without `--l10n-tool`
  the widths are not checked (a warning says so; the token check runs anyway).
* **Shipped output** (`--ship-out FILE`): the same rows in the shipped form
  (`id, english_hash, translation, flags`, [L10N.md](L10N.md) 2) under the
  title line the game's import writes: byte for byte the file the game's
  import makes from the map (section 8).
* **Output.** `game.tsv` with the export's revision; the notes column says
  `ps2 <match>` or `fan ...` (`fan ... glossary` with glossary terms). The
  report (`--report`, default `<out>.report.txt`) lists every catalog text with
  its origin and reason, the counts, database codes outside the game table,
  characters the font lacks, every text with several official translations
  (each variant with its places, for a look at their meaning), the variants the
  checks dropped, the overrides used and not applied, the glossary rows, the
  moved line breaks, the refused wraps, the squeezes and the rejections. Both
  are derived from the game: keep them local. `--language-ini NAME` writes
  `language.ini` beside the output: the committed one (`data/lang/<code>/`)
  with another name, which the build copies over it (`cmake/copy_lang.cmake`
  copies `local/lang/<code>/*.ini` after `data/`; keep the overrides and the
  glossary outside `local/lang/`, e.g. in `local/l10n/`).
* **Spanish and Italian.** `--lang es` / `--lang it` run the same path (no fan
  catalog: English where the disc has nothing usable); with `--language-ini`
  they become local packs of their own (`local/lang/es/`, `local/lang/it/`).
* **Tests**: `python -I tests/test_ps2_pal_import.py` builds ISO 9660, AFS and
  IGB containers with made-up strings in memory (no game data).

On the owner's disc (corpus `44d775ae...`, 4,512 texts), with a local list of
5 overrides (3 `place:` for the two shop prompts and the donation choice, 2
`official`) and 19 glossary rules: German 4,348 official (4,320 exact, 3
normalized, 2 loose, 18 platform wording, 2 minor wording, 3 override), 164
fan (72 memory card texts with other PS2 English, 36 reworded, 24 card names,
18 rejected by the lint, 6 other button / icon tokens, 4 other numbers, 1
other rank letter, 1 blank, 1 with platform cells, 1 lost `:`), none English;
29 id rows; 51 texts with several official translations in the report; 42 fan
rows with glossary terms (1 more kept as written: too wide with them); 8
texts with moved line breaks, 1 refused wrap, 95 squeeze flags.
Lint of the result: 4,400 OK, 98 squeezed, 46 warnings (26 other leading or
trailing `{BR}`s than the English and 19 other numbers, 2 of them both: the
19 are written-out numbers, thousands separators, leading zeros and the two
overridden texts; 3 fan rows outside the corpus), no errors. Of the 138 memory
card texts 64 are official now (options, difficulty, Digimon creation and
naming, the save and quit questions). Italian: 4,360 official, 152 English;
Spanish: 4,287 official, 225 English (71 of them other tokens or their order);
both lint clean, no overrides.

The catalog after these checks passes `dw4_l10n lint` (which reads it with
the engine's own catalog parser) with no row rejected. The in-game checks
below ran with the catalog before them (4,286 official texts, 31 id rows; a
Release build of this tool's branch, every run hidden and muted); a rerun with
the current one is open: every test run read "game.tsv 4546 texts, 0 rejected"; the
save state suite (work/dref/checks/st, its 17 cases one after another) 17/17
identical after loading; det.sh's new game into dng101b1, both runs
fingerprint 4004f056 and audio 396cb219, as in English (the text never reaches
the simulation); a new game's text trace showed the memory card check (a fan
row) and the character creation texts (official) with no miss; F1 > Settings
shows the pack under its `--language-ini` name.

## 8. The game's own import (from 0.2.3)

### What the player does

F1 > Settings > Language > **Import from a PS2 PAL disc...** (the console menu:
General > the row of the same name) opens the system's file dialog (Android:
the system picker, the same one the GameCube import uses; its `content://`
answer is read through SDL as a path is). The player picks their own image of
the European PlayStation 2 release (SLES-53405, a plain `.iso` of 2,048-byte
sectors). A worker thread reads it in place (the game keeps running; the row
shows "Reading the PAL disc's text... N %" and a Cancel), then the language
list has three more entries:

| Entry | Code | Rows (owner's disc) | Where the disc has no usable text |
| --- | --- | ---: | --- |
| Deutsch (PAL) | `de-pal` | 4,545: 4,377 official, 168 fan | the DW4_PC fan translation's row (`lang/de/game.tsv`) |
| Español (PAL) | `es-pal` | 4,328 official | English |
| Italiano (PAL) | `it-pal` | 4,400 official | English |

They live in `data/lang/<code>/` of the game's own folder (`app_root()`: the
program's folder on the PC, `Android/data/org.dw4pc.game/files` on Android),
never in the program's `lang/`, which an update replaces; the game finds both
(`Languages::discover(lang_root, user_root)`; a code the program's `lang/`
has wins). Each pack: `game.tsv` (the shipped form, its first line says what
it is), `language.ini` (the name, the corpus revision, `pal_map=` the first
16 hex digits of the SHA-256 of the map it was made with) and, for German, a
copy of the fan pack's `textures.tsv` (the GameCube disc's German pictures).
The selection is kept across the import; choose a PAL entry under Language
like any pack (`settings.ini` `[preferences] language=de-pal`). Importing
again rebuilds the three packs.

An update that brings another map (new or changed fan rows, changed English
texts, another revision) leaves the imported packs as they are, but they may
then hold stale fan rows and miss new ones. `Languages::discover` compares each
imported pack's `pal_map` with the program's `lang/pal_map.tsv`
(`pal::import_outdated`; a `-pal` pack without the key counts as outdated):
the log names it and the Language setting (F1 Settings, the console's
General page) shows "... was imported by an earlier version of the game:
import the disc again ..." until the player imports once more. The pack stays
selectable meanwhile (each text is still checked against its English hash).

The first start's disc picker recognises the PAL image too: it offers the
import ("Import the text" / "Not now"), shows its progress in the game window
and then asks for the GameCube USA disc, which the game plays. The North
American PS2 release and other PS2 discs are named and refused there.

**Refusals** (nothing is written; the message says which):

* not a disc image (no ISO 9660 file system: an archive, another file); a
  folder; PCSX2's compressed images (CHD, CSO, ZSO), a gzip file and a `.bin`
  rip of raw 2,352-byte sectors are named with the way to a plain `.iso`
  (chdman, maxcso, an unpacker, a BIN to ISO converter);
* a GameCube image (ISO / GCM, Dolphin's RVZ, WIA, GCZ and CISO): the import
  wants the PS2 disc;
* the North American PS2 release (`SLUS-...`: its text is English only), a
  PAL release of the game with another serial, a PS2 disc of another game,
  an ISO without `SYSTEM.CNF`;
* a damaged or cut image (a directory, AFS table or IGB document outside its
  data, a read that fails, a directory linked twice, more than 32 MB of
  directories: the walk reads every directory once and checks the Cancel at
  each, so a crafted image cannot keep it, or the first start's picker,
  busy);
* a hash mismatch: when more than one text in twenty of a language fails its
  hashes (a modified copy or another version of the disc). Fewer failures
  are left out one by one (German: the fan row in their place, Spanish and
  Italian: English) and counted in the log and the outcome's sentence. Fan
  rows with a glossary term whose fan text is not the map's (an edited
  `lang/de/game.tsv`) keep their own wording and are counted apart ("fan rows
  not the map's"): the disc is not blamed for them;
* a missing map (`lang/pal_map.tsv`: reinstall the game) and Cancel.

### The map: `data/lang/pal_map.tsv`

Committed and packaged (the PC zip's `lang/pal_map.tsv`, the APK's asset
`lang/pal_map.tsv`, which the game copies into `lang/` like the packs). UTF-8,
LF, one record per line, the first cell its kind:

    # comments
    revision  <the English corpus SHA-256 the catalogs were made for>
    disc      SLES_534.05                  (the executable SYSTEM.CNF boots)
    dbstage   dng101b1                     (the stage whose packs give the database)
    fan       de <SHA-256 of the fan file the map was made with>
    language  de de-pal Deutsch (PAL) ger <rows> <SHA-256 of the expected game.tsv>
    row       lang id english_hash source base_hash edits flags result_hash ps2_english_hash

per catalog row, in the catalog's order:

* **id**, **english_hash**: the row's first two cells in the shipped form.
* **source**: `<stage>/<mswkName>` (the first string of that name in the
  stage's `separate/<variant>_pack.igb`), `db:<table>:<row>:<column>` (the
  database cell in `dbstage`'s pack) or `fan` (the fan translation's row
  with this id and hash).
* **edits**: what turns the source's text (in the token form, positions in
  UTF-16 units) into the row's: items `pos,len,part[,part...]` separated by
  spaces, in order, each replacing `len` characters at `pos` by its parts:
  `w` + `s` / `b` letters (spaces and `{BR}`s: the moved line breaks of the
  wrap pass) or `d<from>.<len>@<place>` (that piece of another place's text
  on the disc: a glossary term of a fan row, e.g. a skill's official name).
  No literal text: an edit never brings words of its own.
* **flags**: the row's flags (`squeeze=0.95`), `-` for a fan row's own.
* **base_hash**, **result_hash**, **ps2_english_hash**: the first 16 hex
  digits of the SHA-256 of the text before the edits, of the row's text and
  of the PS2 English at the same place (`=` when that is the catalog's own
  English, `-` when not checked).

A row whose source is missing, whose texts do not hash as the map says, or
whose edits do not fit is left out (German: its fan row). For a fan row with
edits whose fan text changed since the map was made (another
`lang/de/game.tsv`), the fan row is taken as it is. Fan rows the map does not
name (a newer fan translation) come after the map's rows. The whole file's
SHA-256 against the `language` line says whether the result is byte for byte
the catalog the map was made from (logged: "the map's reference file byte for
byte").

### Making the map: `tools/l10n/pal_map.py`

    python -I tools/l10n/pal_map.py --iso <the PS2 image> --data <extracted GC disc> \
        --source work/l10n/source/game_en.tsv --fan data/lang/de/game.tsv \
        --l10n-tool build/Game/dw4_l10n.exe --out data/lang/pal_map.tsv --work work/l10n_ps2/map \
        --overrides de=local/l10n/ps2_overrides_de.tsv --glossary de=local/l10n/ps2_glossary_de.tsv \
        [--langs de,es,it] [--low-priority]

It runs `ps2_pal_import.py` for each language (section 7: alignment,
checks, overrides, glossary, the wrap / lint loop; German with the shipped
fan translation as `--fan`, Spanish and Italian without one) and describes
every row of its catalog: the place of the official line (the first place on
the disc with exactly that text), the edits (words compared first; every
stretch between two kept words that changed is one edit: moved line breaks
as `w` parts, a glossary term as the longest pieces found on the disc), the
hashes. Before it writes the map it replays it on the disc as the game does
and requires the result to be byte for byte the `--ship-out` catalog
(`work/<lang>/expected.tsv`), and checks that the map holds nothing but
places, positions, flags and hashes (`check_map`; the release's package
rule, `scripts/lang_rules.ps1` `Test-PackagedPalMap`, checks the same and the
committed bytes). The map follows the shipped fan translation: after a new
`data/lang/de/game.tsv` the owner runs it again (a minute).

On the owner's disc (corpus `44d775ae...`, fan file `16019b14...`, the 5
overrides and 19 glossary rules of section 7): German 4,377 official rows
(4,348 texts and 29 id rows) and 168 fan rows, 37 of them with glossary
terms as disc pieces; Spanish 4,328 rows (41 id rows), Italian 4,400 (40);
the map 898,563 bytes, 13,273 rows. (Release 0.2.3, int-023: the fan file
of feat-de-022's map, `980b73d0...`, gained the pause Device Folder's hint
"Select an Item. {Y} Equip", a text the port composes and the disc does not
have; the map was made again and differs from the earlier one only by the
`fan` and the German `language` line and that fan row at the German rows'
end. Spanish and Italian show the English hint, as every text their disc
lacks. The rows of the earlier map are 4,544 German, 167 of them fan. The
game's own import with the new map writes `de-pal` / `es-pal` / `it-pal`
byte for byte as the tool, md5 `6f1d22c8` / `312893ea` / `50c49996`, each
with `pal_map=60d094d2cfc9db26`; [ROUND_INT_023_NOTES](https://github.com/Dekirai/DW4_PC/blob/027be8840cf67befdf05f7c28290fd0e807b28c3/docs/ROUND_INT_023_NOTES.md) 7.)

### The code

`dw4/i18n/pal_import.hpp` (`src/i18n/pal_import.cpp`, part of the engine
library for the game's Shift-JIS table) does it all on an `ImageReader`
(a size and reads at an offset): `identify` (GameCube magic, ISO 9660,
`SYSTEM.CNF`'s serial, the game's files), `import_disc` (the catalog
`NDMW.IGB` with the engine's `read_igb_document` / `read_resource_catalog`,
the AFS tables, only the packs the map names: the language's for its places
and the `eng` ones for the English check; the strings of `beFontInfo` lists
and the `beDBManagerInfo` cells; glyph-slot kanji to letters, the Spanish and
Italian slash cell, `encode_tokens`; the map's rows), `write_languages`. The
game's side is `src/game/pal_import_job.cpp` (the dialog, the worker thread,
`SDL_IOStream` for paths and `content://` URIs, the F1 rows' status) and the
first start's `offer_pal_import` (`game_main.cpp`). `dw4_l10n pal-import
--iso IMAGE --map FILE --fan FILE --out DIR` runs the same code outside the
game (exit 1 when a result is not the map's reference file). Test runs:
`DW4_PAL_IMPORT=<image>` imports at the start, `DW4_PAL_DIR` names the
output folder.

**Checks.** `tests/pal_import_tests.cpp` (CTest `pal_import`: the decoding,
the edits, ISO 9660 with a crafted looped tree and the cancel, every refusal
and the named containers, the written packs, their `pal_map` and
`import_outdated`, a failed write), `tests/pal_import_job_tests.cpp` (CTest
`pal_import_job`: a UTF-8 path with an umlaut and kanji opens through SDL, a
folder is named, the outcome's sentence) and
`tests/test_pal_map.py` (the map on the synthetic ISO / AFS / IGB discs of
`test_ps2_pal_import.py`: no disc text in it, the replay's fallbacks; with
`DW4_L10N=<dw4_l10n.exe>`, as `scripts/release.ps1` sets it, the game's code
on the same discs: byte for byte the expected files, the refusals, a changed
text left out, a hash mismatch). On the owner's disc `dw4_l10n pal-import`
wrote the three catalogs byte for byte as `ps2_pal_import.py --ship-out`
(the map's reference files).

## 9. Checks of the import for 0.2.3 (27.11.2026)

On feat-de-022 after the merge of `main` as signed for 0.2.2 (`d30249d6`, a
draft never published; no conflict), at `f18139e5`, hidden and muted, at idle
priority behind a load gate:

* **Packaging.** `release.ps1`'s list of the APK's assets refused
  `assets/lang/pal_map.tsv`, which its own `Test-PackagedLanguage` requires: a
  release run would have stopped at the APK (fixed in `f18139e5`). What the
  import writes (`<code>-pal`) is ignored under `data/lang/`, stops the Gradle
  build when it lies there and is left out by CMake's install. Release.ps1's
  checks on stand-in zips: the committed `lang/de/game.tsv` with the map
  passes; a `lang/de-pal/game.tsv` beside them and a zip without the map are
  refused.
* **Builds** `rel` (`DW4_ONLINE_DEV` OFF) and `dev` (ON, with the tests): no
  error, 138 / 151 warning lines as before the merge.
* **Python tests**: `unittest discover` over `tests/test_*.py` (51, with
  `DW4_L10N`: the game's import on the synthetic discs, the hash mismatch
  among them), `cli_tests.py`, `catalog_cli_tests.py`,
  `test_run_verdicts.py`: passed.
* **The owner's disc.** `pal_map.py` again: the committed map byte for byte.
  `dw4_l10n pal-import` and the game's own import (`DW4_PAL_IMPORT`, the F1
  Settings tab open: "Reading the PAL disc's text... 80 %" with *Cancel the
  import*, then the outcome as a notice and under the button) wrote
  `de-pal` / `es-pal` / `it-pal` byte for byte as the tool (md5 `7c652c81` /
  `312893ea` / `50c49996`), in under a second. Refused in the game, in red
  under the button: a file of zeros (no ISO 9660 file system), the GameCube
  USA image ("This is a GameCube disc image..."), a folder (the system's
  "cannot open" message, in the system's language).
* **det** (`det.sh`'s runs with `--mute`): English twice and *Deutsch (PAL)*
  twice, each `4004f056` / `396cb219`. **Save states** with *Deutsch (PAL)*:
  17 of 17 identical after loading.
* **F1 pictures** (eight tabs plus Graphics, Second screen and LAN, at 100 %
  and 231 %, and the console menu's General page) against the 0.2.2 draft's
  program (never published): 17 of 23 identical (Online among them); Settings
  differs by the
  import button and its line, Graphics and Second screen by the scroll bar
  only (the page is one row longer), each at both scales. (Seven tabs since
  Data Overflow's Gameplay tab was removed; the "General page" picture,
  taken with `DW4_MENU_TAB=General`, which is no one-shot, showed the
  default Saves page: [ROUND_INT_023_NOTES](https://github.com/Dekirai/DW4_PC/blob/027be8840cf67befdf05f7c28290fd0e807b28c3/docs/ROUND_INT_023_NOTES.md) 4 compares the real one.)
* **Deutsch (PAL) on screen** (1920x1080): character creation, the status
  window's techniques, a talk at the Digi-Labor, the menus of the Data
  manager, Disk, Weapon and Chip shops. Every text inside its box, umlauts
  drawn, no raw token; the text traces show 16 and 243 texts and no catalog
  miss. The title menu ("Game Start" / "Option") is a picture of the USA disc
  and stays English, as with the fan translation.
* **Not run**: the console menu scripts d1-d8 and e1 and `ctest` (the load
  gate gave up); the package dry run, the APK build and `relcheck` (stopped
  by hand for the stage's time; the package rules were checked on stand-in
  zips only); the import on the Android emulator (its x86_64 image needs
  another native build of the APK, and the system picker cannot be driven
  there without a window).

## 10. The review of feat-de-022 and its fixes (27.11.2026)

The review of `e6fe8130` found eight points; all held up when checked (two
were the same one). Fixed in `d4e6f2a0`:

* **The first start's path** (twice in the review): `offer_pal_import` got
  `chosen.string()`, which is the ANSI code page on Windows; SDL opens UTF-8,
  so an image below a folder like `C:\Users\Jürgen\` never reached the import
  offer and fell through to the GameCube check. It now takes the path and
  hands SDL `path_to_utf8` (the F1 row always got UTF-8 from the dialog).
* **The ISO 9660 walk** had no list of visited directories: a crafted image
  of a few KB whose directories all point at the next level multiplied the
  work per level (the import hung at 0 %, its Cancel did nothing, the first
  start froze). Every directory is read once now (a directory linked twice is
  a damaged image), 32 MB of directories at most, the Cancel at each one.
* **write_languages** checked the stream before its last flush; it checks
  after `close()` now and removes the part file (a full disk could have put
  an empty `language.ini` over a good one; derived from the code, a failing
  flush cannot be made here).
* **An update's other map** left imported packs stale without a word:
  `language.ini` records `pal_map=` and an outdated import is named in the
  log, under F1's Language and on the console's General page (section 8).
* **The outcome's sentence** said "stay as before", which was wrong: the
  disc's misses show the fan row or English, and edited fan rows with a
  glossary term are counted apart now (`fan_changed`, "fan rows not the
  map's").
* **CHD, CSO, ZSO, gzip and raw BIN images** are named with the way to a
  plain `.iso` (Dolphin's WIA, GCZ and CISO count as GameCube images); a
  folder gets the game's own sentence instead of the system's (the small
  point left from section 9).
* **Section 9's counts**: 23 F1 pictures, not 22; the package and the APK
  were stopped for time, not by the load gate.

**Checks** on `d4e6f2a0`, hidden and muted, at idle priority behind the load
gate: builds `dev` and `rel` without error (151 / 138 warning lines, as
before); `ctest` 88 of 88 (with the new `pal_import_job`); Python 52 tests
(`unittest discover` with `DW4_L10N`, among them the edited glossary fan
row), `cli_tests.py`, `catalog_cli_tests.py`. The owner's disc: the game's
own import wrote `de-pal` / `es-pal` / `it-pal` byte for byte as before
(md5 `7c652c81` / `312893ea` / `50c49996`, each with its `pal_map=`);
refused with the new sentences: a file of zeros, a CHD stand-in, the
GameCube image, a folder. The same packs without `pal_map=` (an earlier
build's) were named in the log and in amber under the F1 button and on the
console's General page. det English twice and with *Deutsch (PAL)* twice,
each `4004f056` / `396cb219`; save states with *Deutsch (PAL)* 17 of 17
identical after loading; the console menu scripts d1-d8 and e1 and the
General page script with the import row focused (new and outdated packs):
no failed expect.

**Packaging** (02.12.2026, on `d4e6f2a0`, the checkout clean as
`package_windows.ps1` requires): the dry run `-NoPins` built the zip with
`lang/de/game.tsv`, `language.ini`, `textures.tsv` and `lang/pal_map.tsv`,
no `<code>-pal`. The Gradle debug APK (arm64-v8a) carries
`assets/lang/de/*` and `assets/lang/pal_map.tsv`, nothing else under
`assets/`, all of them inside `release.ps1`'s list of the APK's assets.
`release.ps1`'s own `Test-PackageFiles` / `Test-PackagedLanguage` (taken from
the script) pass both, and refuse a zip with another `lang/de/game.tsv` and
one carrying `lang/de-pal/game.tsv` (a stand-in text). A stand-in
`data/lang/zz-pal/game.tsv` stops the Gradle build (`copyLangAssets`: "never
goes into an APK").

**Not run**: the import on the Android emulator or a device (an x86_64 APK
and the system picker driven by hand); Deutsch (PAL) in the shops' buy lists
with prices and in the item list (the tour opens the shops' main menus only).
