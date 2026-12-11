# Credits and provenance

`nx2-ps5-save-sync` was written from scratch for this project. The following
third-party projects and components were used as **references**, as the build
toolchain, or as data. No third-party source code is included in this repository
unless explicitly listed below.

## Referenced projects (not distributed here)

| Project | How it was used |
| --- | --- |
| **Garlic SaveMgr** (PS5 payload) | Its `/api/status`, `/api/saves`, `/api/mount`, `/api/files`, `/api/download_file`, `/api/upload_file`, `/api/icon`, `/api/users`, `/api/unmount` HTTP API is what the PS5 side talks to. The client in `app/source/ps5.c` is an independent implementation based on the observed protocol. |
| **JKSV** (Switch / Switch 2 save manager) | Inspiration for the large-tile game picker UI; its FTP server was used during development to read files from the SD card. No JKSV code is included. |
| **stellar-blade-save-converter-v2** | Reference for the UE4 GVAS "platform header + payload" conversion principle, which `app/source/gvas.c` implements independently. Its save fixtures were used only for local testing and are not included. |
| **kaiHEN / OunceCake** | Reference for Switch 2 homebrew conventions (NACP handling, CJK bitmap glyph source — see below). No code is included. |

These projects were kept outside this repository during development so that
their own licences and ownership are not affected by this release. Please refer
to the respective upstream projects for their terms.

## Build toolchain and linked libraries

- **devkitPro / devkitA64 / libnx (libounce)** — the Switch 2 homebrew toolchain.
- **zlib** and **libjpeg** — taken from devkitPro's `portlibs/switch`; used by
  `app/source/image.c` to decode PNG and JPEG artwork. Their own licences apply
  to those libraries.

## Generated glyph data

`app/source/font_cjk.c` contains 7461 16×16 CJK bitmaps (GB2312 plus kana). They
were extracted from the 16×16 bitmap font that accompanies kaiHEN/OunceCake, so
the file is **generated third-party font data**, not original code, and the
upstream font's licence terms should be considered before redistributing it.

If you need a clean-room release, generate a replacement table from a font with
a known licence (for example GNU Unifont) using the same `OzCjkGlyph` layout
declared in `app/source/font_cjk.h`, then run `tools/check_font.py` to confirm
every character the UI uses has a glyph.

## Artwork

`icon.jpeg`, `ps5.jpeg`, `ns2.jpeg` (and the derived `app/icon.jpg`,
`app/assets/*.jpg`) are the application's own artwork supplied for this project.
`tools/make_assets.ps1` regenerates the embedded assets.

## Research notes

`docs/pragmata-re-engine-saves.md` documents the observed structure of a game's
save container. It contains measurements and field names only; no game data,
executables, keys, or account identifiers are distributed with it. The test
fixtures under `tests/fixtures/` are synthetic / anonymised examples.
