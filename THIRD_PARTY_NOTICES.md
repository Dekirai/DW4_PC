# Third-party notices and provenance

The MIT license in this repository covers the new DW4_PC code, except where
an individual file or the notices below identify an upstream adaptation. It does not
license Digimon World 4 or its game content. Users supply their own local data.
The source tree contains no original game executable or model files.

## Kuzuhamon Maid Mode

The file `kuzuhamon.dw4form` of a release, an APK and a program with the extra
form inside contain an adaptation of
[Kuzuhamon Maid Mode](https://sketchfab.com/3d-models/kuzuhamon-maid-mode-86adc1b622e540e1b42e94042b4d62b7),
listed by [DrewsDigitalDesigns](https://sketchfab.com/drewsdigitaldesigns) as a model
from Digimon ReArise under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
DW4_PC converts the geometry and textures, adjusts the scale and animation timing,
and adds grip joints and weapon-specific poses. The model is separate from the
MIT-licensed code. The underlying character belongs to its respective rightsholders.

## Runtime and dependencies

Windows packages link the Microsoft Visual C++ runtime statically
(`DW4_STATIC_RUNTIME`, on by default in `CMakeLists.txt`), so they ship no
Visual C++ redistributable DLLs. The runtime is a Microsoft component, not
covered by the project's MIT license.

The native application builds these pinned dependencies using CMake:

| Dependency | Pin | License |
| --- | --- | --- |
| [SDL](https://github.com/libsdl-org/SDL) | `fa2c02bb6e21974a89ea9824bc53c9932abe5f9c` (3.4.16) | zlib, upstream LICENSE.txt |
| [Dear ImGui](https://github.com/ocornut/imgui) | `f1cc2ae15e53a861a874c3034aae6798fde194ab` (1.92.9b) | MIT, upstream LICENSE.txt |
| [pl_mpeg](https://github.com/phoboslab/pl_mpeg) | `c871f2be022ece7ef4f64230b4fb8e1fb9eb6023` | MIT (SPDX in pl_mpeg.h), `licenses/pl_mpeg-MIT.txt` |
| [stb](https://github.com/nothings/stb) (stb_image, stb_image_write) | `2c980bb59875b0d32144a71867fbdebb2f77cd20` | MIT or public domain (LICENSE), installed as `licenses/stb.txt` |
| [Zstandard](https://github.com/facebook/zstd) (decoder sources) | `v1.5.6` | BSD-3-Clause (LICENSE), installed as `licenses/zstd.txt` |

stb reads and writes the PNG files of texture packs and texture dumps.
Zstandard decodes RVZ disc images when they are converted to a plain image.
pl_mpeg decodes the MPEG-1 video of the opening movie; the program stream
demuxer and the movie's ADX sound use the project's own parsers.

Switch 2 Pro Controller adaptation: `src/game/switch2_pro.cpp` adapts the
protocol of SDL 3.4.16's `src/joystick/hidapi/SDL_hidapi_switch2.c` (at the SDL
pin above; "Code and logic contributed by Valve Corporation under the SDL zlib
license"): the start commands, the flash reads of the stick calibration and
their arithmetic, the player light command and patterns, and the layout of
input report 0x05. Copyright (C) 1997-2026 Sam Lantinga; the zlib notice is
retained at the top of that file and SDL's license is installed as
`licenses/SDL.txt`. Altered for this port (the file says how): Windows' HID and
WinUSB APIs in place of libusb, the commands as data with their replies
checked and logged, a plausibility check of the calibration, the port's own
state machine and threads. The layout of input report 0x09 follows the
measurement published by the [procon2-mac](https://github.com/caqlayan/procon2-mac)
project (MIT); no code of it is included. The USB descriptors, report ids and
the Microsoft OS descriptor of the controller were cross-checked with
[ndeadly/switch2_controller_research](https://github.com/ndeadly/switch2_controller_research)
(a research reference, not included).

Earlier builds (round "libusb", `docs/ROUND_LIBUSB_NOTES.md`) shipped libusb
1.0.30 (LGPL-2.1-or-later) as a separate `libusb-1.0.dll` for this controller.
It is no longer built, shipped or loaded: SDL is configured without libusb
and told never to load one.
`cmake --install` includes the dependency license files. Binary packages must
retain them. The core parsers and command-line tools have no external libraries.

Lua 4 format and execution reference:
[official Lua 4.0.1 source](https://www.lua.org/ftp/lua-4.0.1.tar.gz),
SHA-256 `df746e149cf6939e90009d2e540eee918d585b4d1bc6d68b19316a050d484d2a`.
The bounded C++ chunk reader and interpreter are independently implemented;
Lua C source is not linked or vendored. An unmodified official x86 interpreter
was built only as an ignored local validation oracle for original boot chunks.
The native runtime intentionally has no Lua file, OS or network libraries.
See `docs/LUA4.md` and `docs/research/STARTUP_HOST_RESEARCH.md` for the supported profile
and independent comparison evidence.

Research reference: [ivanno4317/dw4-gc](https://github.com/ivanno4317/dw4-gc)
at `794294e17fef0b3ab5eeb15fda9bd57b0dc98a2b`. Its root license is CC0-1.0;
several bundled SDK and library files have their own notices. This milestone
does not vendor its code. The DOL checksum is used to identify the supported
build. Its audit notes (`docs/UPSTREAM_AUDIT.md`) were removed from the tree
and remain in Git history.

Additional IGB format research reference:
[mateon1's IGB exploration](https://gist.github.com/mateon1/b123a53d824305767989ebc2ba3e5814).
Its implementation is not included or executed as a dependency. The native
metadata/object readers, catalog and texture decoders are independently written,
bounds checked and validated against local files and synthetic fixtures.
This is a research loader, not an Alchemy
engine implementation.

Animation decoder adaptation:
[korenkonder/enbrip](https://github.com/korenkonder/enbrip), MIT license,
commit `461b7818ec4b1b20ed68b4a7935250f3b4b4ce18`. Version 0.6 adapts the packed
decoding and interpolation algorithms in `src/enbaya.cpp`. The upstream guest
pointers and incremental seek state are replaced by checked little-endian
cursors and bounded immutable samples. The encoder is not included.
Copyright (c) 2020-2025 korenkonder; the complete notice is retained in
`licenses/enbrip-MIT.txt` and installed in every package. See `docs/ENBAYA.md`
for tests and compatibility limits. Skinning and animation graph composition
use independently verified original matrix/graph evidence.

BNR format checks were compared with Dolphin's
[VolumeGC](https://github.com/dolphin-emu/dolphin/blob/master/Source/Core/DiscIO/VolumeGC.cpp)
and [RGB5A3 decoder](https://github.com/dolphin-emu/dolphin/blob/master/Source/Core/VideoCommon/TextureDecoder_Generic.cpp).
They are format references, not linked dependencies or vendored code.

## OpenVR (Windows)

Copyright (c) 2015, Valve Corporation
All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
this list of conditions and the following disclaimer in the documentation and/or
other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its contributors
may be used to endorse or promote products derived from this software without
specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
