# Adding playable forms

## Kuzuhamon Maid Mode

Species 16 is an online form. She is not a starter. Since 0.3.2 every player
who has finished the story on Normal gets her: she stands at the Digi-Lab
from the next *Play* on. She counts for the achievements, but no achievement
needs her. Other players see her in the lobby and in their party. The server
says for each seat who may play her, whether or not the build contains the
model. LAN and the offline release refuse a card with her. An online
development build can open an existing offline test card.

Her level, EXP, skills and boosts are separate. Her starting stats and
techniques use Cl-Angemon's tables. The runtime actor provides the attack
sequences and gameplay timing. Inventory, Bits and story progress belong
to the character. The engine keeps the original sixteen rows in their
original order and adds progress only for entitled players.

## Build the model

Use a local copy of the credited [source](../../THIRD_PARTY_NOTICES.md#kuzuhamon-maid-mode).
Keep it outside Git. Only conversion uses Python 3.10+, NumPy and Pillow.
Point the command at the directory containing `chr566.fbx`, `chr566a01.png`
and `chr566a02.png`.

```powershell
python tools/forms/import_kuzuhamon.py ../models/source local/kuzuhamon.dw4form
python tools/forms/test_import.py -v
```

CMake embeds the file in the Windows executable and Android native library
when present at configure time. A local build may specify a different path
with `-DDW4_KUZUHAMON_PACK=...`, or leave it out with
`-DDW4_EMBED_KUZUHAMON=OFF`. A game without it inside reads
`kuzuhamon.dw4form` beside `DW4_PC.exe`, or from the APK's assets, and takes
only the file whose size and SHA-256 stand in `src/game/form_file.hpp`
([how a release carries it](../../docs/RELEASE.md#1a-built-by-github)).
Change that line with the model. Without any of them the game still runs the
original forms, and she can be played there too: she looks like Agumon, and
the game says so once.

The importer replaces its output only after conversion succeeds. Its
default height of 13.965 units matches the mean height of WereGarurumon's
two idle animations. Use `--height` for another scale.

## Extending the roster

1. Append a stable ID in `include/dw4/engine/extra_forms.hpp`. Pick the
   actor, growth, techniques and weapon tables explicitly. Keep the four
   starters and the original card rows intact.
2. Update the per-form rules in `src/engine/playable_forms.hpp` and the
   Digi-Lab, HUD, portrait, attack and shadow paths together. Keep the
   renderer independent of progression and damage.
3. Extend the card and snapshot layout with bounds and version checks.
   Check the wire contract and every join, carry, reload and resync path
   before admitting a new ID. Never derive a grant from a model or save.
4. Add synthetic importer, form, save and online fixtures. Run
   `ctest --test-dir build/Release --output-on-failure` with game data.
   Test a denied player, an admin, the return to a regular form, and
   the same party from both clients after a restart.


## Input and animation

The reader targets the binary FBX 7500 export with one triangulated mesh,
direct per-vertex normals and UVs, two materials, and up to two influences
per vertex. The supplied export has 10,982 vertices, 12,325 triangles and
59 weighted joints. Triangles bound entirely to `J_weapon` form a separate
part so the host can hide the original prop while a retail weapon is equipped.
The converter checks the wrist and weapon indices and bind position against
the known chr566 export. A different rig needs its own mapping.

The exporter named the populated takes `chr565_*_rd` even though the mesh is
`chr566`. The importer skips empty takes and expects all twelve codes
`ba01`, `ba02`, `bb01`, `bd01`, `bd02`, `bd03`, `bg01`, `bn01`, `br01`, `bs01`,
`bv01` and `fe01`. It samples the actual key span at about 30 Hz, including
both endpoints. Translation, XYZ Euler angles and scale use linear
interpolation between sparse keys. FBX spline tangents are not evaluated.

The output uses +Y up, +Z forward and a top-left texture origin. The importer
removes horizontal `J_root` travel and applies one scale and ground offset
from `bn01` across all takes. This preserves vertical motion. Parts of the
hair and clothing can cross the ground during the fall and recovery takes.

## Weapon motion

The current pack has 61 joint slots and 52 takes. The 59 weighted joints and
12 source motions remain. `weapon_motion.py` adds 40 variants, one set of
four per supported skill and hand combination. Each has a four-character
name such as `w41a`. The digit after `w` is the retail weapon skill from
0 to 5. The next digit is 0 for one weapon or 1 for a pair. The final
letter is i for idle, r for running, a for the first attack or b for a
follow-up. Shot and Crush always use pairs.

`POSES` holds upper-arm, forearm and weapon directions at rest, wind-up and
contact. The converter rotates the two arm segments about their joints,
preserves their lengths and moves the hanging sleeves with the wrist and
elbow. Each arm retains its own timing. Virtual joints 59 and 60 supply
right and left grip transforms in model space. Their local Z points along
the blade or the barrel. The game accounts for the native mesh axes,
including left weapons that reuse a right mesh. The visual scale is 0.55 for
guns and claws and 0.66 for the remaining families. Scale is applied at the
grip, before the world transform, for both the visible mesh and its shadow.

The host selects a take from the active skill and visible attachments.
It crossfades on the simulation clock. The retail action still supplies
hit tests, projectiles, range, cooldowns and sound. Rebuild the pack after
changing a pose. An older twelve-take pack only has the common motions.

For Shot, both barrels must point forward at tick 16 of 37, when the
first visible projectile samples their height. Recoil follows that frame.
Paired melee motions stagger the off hand by the interval between visible
swipes. For Crush the contacts are at ticks 17 and 28 of 43. If changing
the driver, check the attack durations in `ExtraFormView::animate`, the
delays in `directions` and the hand chosen by `align_attacks` together.

## DW4FORM1 layout

All numbers are little-endian. Integers are unsigned 32-bit values and
floats are IEEE 754 binary32. There is no alignment padding.

1. Eight ASCII bytes `DW4FORM1` followed by the species ID, joint count,
   part count and clip count.
2. Per part, write flags (bit 0 marks the weapon), texture index (0 or 1),
   vertex count and index count. Each vertex contains three position floats,
   three normal floats, two UV floats, two weight floats and two zero-based
   joint indices. A triangle list of part-local indices follows.
3. Two PNGs, first `a01` then `a02`, each preceded by its byte count.
4. Per clip, write an eight-byte ASCII code padded with zeros, the frame
   count and duration in seconds as a float. Each frame contains one 3×4
   row-major affine matrix per joint. Apply it to a column vector in raw mesh
   space. The matrices already include the inverse bind and game scale.

## Asset-free checks

```powershell
python tools/forms/test_import.py -v
```

The tests use synthetic records and meshes. They cover compressed and plain
arrays, malformed ranges and triangle lists, weapon splitting, stance height,
joint hierarchy transforms, inverse bind application, root travel, rigid arm
rotations, the six guards, loop endpoints, return to guard, paired contact
timing and pistol recoil.
