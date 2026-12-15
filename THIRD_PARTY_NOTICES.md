# Third-party notices

Nitro Sound Studio is licensed under the GNU General Public License v3.0 (`LICENSE`).

## Source code

As section 6(d) of the GPL-3.0 allows, the Corresponding Source of each package is offered from the same place as the package:

- **Nitro Sound Studio:** <https://github.com/Bloomy52/Nitro-Sound-Studio>. Each release is tagged, and its release page has the source archive next to the packages.
- **Qt and the other bundled libraries:** from the upstream locations linked below, for the versions the package was built with.

Nitro Sound Studio includes, adapts or bundles the following third-party code. Each component keeps its own license. In a packaged build, the license texts are in the `licenses/` folder next to this file (on macOS, also inside `Nitro Sound Studio.app/Contents/Resources/`).

## In the source code

| Component | Where | License | Used for |
| --- | --- | --- | --- |
| [miniaudio](https://miniaud.io) v0.11.26 | `third_party/miniaudio/` (header and license unchanged) | Public domain (Unlicense) or MIT-0, at your choice; see [`third_party/miniaudio/LICENSE`](third_party/miniaudio/LICENSE) (`licenses/miniaudio-LICENSE.txt` in packages) | Live audio output (`src/playback.cpp`, `src/miniaudio_impl.cpp`) |
| [sdatxtract](https://github.com/oreo639/sdatxtract) by Oreo639 | INFO record layouts and INFO/FAT table walks adapted in `src/sdat_catalog.cpp` | MIT; see [`src/sdatxtract-LICENSE.md`](src/sdatxtract-LICENSE.md) (`licenses/sdatxtract-LICENSE.md` in packages) | Reading the SDAT catalog |
| [FSS](https://github.com/fincs/FSS) by fincs, also used in [SSEQPlayer](https://github.com/kode54/SSEQPlayer) | Envelope fall-rate curve in `src/driver_curves.h` matches theirs | [WTFPL](https://github.com/fincs/FSS/blob/master/COPYING) | Decay and release timing |

## Qt

The window uses the [Qt framework](https://www.qt.io) under the GNU Lesser General Public License v3.0 (`licenses/Qt-LGPL-3.0.txt`, which supplements the GPL-3.0 in `LICENSE`). Packaged builds bundle Qt's libraries, plugins and QML modules unmodified and dynamically linked:

- macOS: the frameworks in `Nitro Sound Studio.app/Contents/Frameworks` and the plugins and QML modules beside them (built by Homebrew)
- Windows: the `Qt6*.dll` files, `plugins/` and `qml/` in `runtime/` (Qt's official MSVC build)

You may replace them with your own build of a compatible Qt version. Qt's source code is at <https://download.qt.io/official_releases/qt/> and <https://code.qt.io>; the Homebrew build's recipe and patches are at <https://formulae.brew.sh>.

Qt itself contains third-party code under its own licenses. Qt lists those components and their licenses at <https://doc.qt.io/qt-6/licenses-used-in-qt.html>.

## Libraries bundled in the macOS package

macdeployqt copies the libraries the Homebrew build of Qt links against into `Nitro Sound Studio.app/Contents/Frameworks`. Their license files are packaged in `licenses/<formula>/`.

| Library | License |
| --- | --- |
| brotli | MIT |
| D-Bus (dbus) | AFL-2.1 or GPL-2.0-or-later |
| double-conversion | BSD-3-Clause |
| FreeType | FreeType License (FTL). Portions of this software are copyright © The FreeType Project (www.freetype.org). All rights reserved. |
| gettext (libintl) | LGPL-2.1-or-later |
| GLib | LGPL-2.1-or-later |
| Graphite2 | MIT, MPL-2.0, LGPL-2.1-or-later or GPL-2.0-or-later |
| HarfBuzz | MIT |
| ICU (icu4c) | Unicode-3.0 |
| libb2 (BLAKE2) | CC0-1.0 |
| libpng | libpng-2.0 |
| MD4C | MIT |
| OpenSSL | Apache-2.0 |
| PCRE2 | BSD-3-Clause |
| Zstandard (zstd) | BSD-3-Clause (or GPL-2.0-only), BSD-2-Clause and MIT |

The LGPL libraries are dynamically linked and may be replaced in the same way as Qt. Their source code is at their projects' sites, and each Homebrew formula at <https://formulae.brew.sh> links the exact source archive it builds.

## Microsoft Visual C++ runtime (Windows package)

The Windows package includes Microsoft's Visual C++ runtime DLLs, redistributed as permitted by the Visual Studio license terms.
