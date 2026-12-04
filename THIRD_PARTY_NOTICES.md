# Third-party notices

DS Studio includes or adapts the following third-party code. Each component keeps its own license.

| Component | Where | License | Used for |
| --- | --- | --- | --- |
| [miniaudio](https://miniaud.io) v0.11.26 | `third_party/miniaudio/` (header and license unchanged) | Public domain (Unlicense) or MIT-0, at your choice; see [`third_party/miniaudio/LICENSE`](third_party/miniaudio/LICENSE) | Live audio output (`src/playback.cpp`, `src/miniaudio_impl.cpp`) |
| [sdatxtract](https://github.com/oreo639/sdatxtract) by Oreo639 | INFO record layouts and INFO/FAT table walks adapted in `src/sdat_catalog.cpp` | MIT; see [`src/sdatxtract-LICENSE.md`](src/sdatxtract-LICENSE.md) | Reading the SDAT catalog |

The Qt framework (LGPL-3.0 / GPL / commercial) is a build dependency and is bundled, unmodified and dynamically linked, in packaged builds of the window.
