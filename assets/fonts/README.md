# The GUI font

**Since 17 Dec 2026 Go uses Figtree** (the owner's choice): `ui-font.*`, the default clock face `clock-hd-bold.*` and the About page's big figures (`tools/make-about-digits.py`). Copyright 2022 The Figtree Project Authors, SIL Open Font Licence 1.1 (`LICENCE-figtree.txt`). `Figtree.ttf` (the variable font, from github.com/google/fonts, `ofl/figtree`) is kept here to regenerate them:
```
python tools/font-rasterize.py assets/fonts/Figtree.ttf assets/fonts
python tools/font-rasterize.py --clock=hd-bold:700:0:320 assets/fonts/Figtree.ttf assets/fonts
```
The first-run setup's big "hello" (`clock-hello.*`, 18 Dec 2026) is Figtree too, at its lightest:
```
LKX_FONT_CHARS=hellobonjourholaciaohallohejolasalut python tools/font-rasterize.py --clock=hello:300:0:240 assets/fonts/Figtree.ttf assets/fonts
```
The rest of this file is about the faces still in Ubuntu Sans and DejaVu.

`ui-font.png` (the glyphs) and `ui-font.json` (their metrics) are **Ubuntu Sans** (version 1.006) rasterised by `tools/font-rasterize.py`, at the sizes and weights the GUI uses (`kernel/text.h`). The build turns them into C (`tools/font2c.py`). The console keeps the video BIOS's 8×16 bitmap font.

- **Font:** Ubuntu Sans, Copyright 2011, 2022, 2023 Canonical Ltd. Designed by Dalton Maag Ltd.
- **Licence:** the Ubuntu Font Licence 1.0, <https://ubuntu.com/legal/font-licence>. It allows the font to be used, bundled and redistributed with software, provided its copyright notice and licence go with it.
- "Ubuntu" and "Canonical" are registered trademarks of Canonical Ltd. LiteKern X is not affiliated with either.

**Licence text:** `LICENCE-ubuntu-font.txt` in this folder (from the Ubuntu Sans repository). Before publishing (Phase 4), also mention the font in the release notes.

`clock-font.png`/`.json` are the lock screen's big clock: the same font, 112 px bold, only digits, `:` and the letters of AM/PM (`--clock`). They're packed into the ramdisk (`fonts/clock.lkxf`) and read when the screen first locks.

To regenerate, for example after changing a size in the tool's `FACES` (needs Pillow):
```
python tools/font-rasterize.py "path/to/UbuntuSans[wdth,wght].ttf" assets/fonts
python tools/font-rasterize.py --clock "path/to/UbuntuSans[wdth,wght].ttf" assets/fonts
```
In WSL the font is at `/usr/share/fonts/truetype/ubuntu/`.

The `clock-hd-*` faces are the lock screen clock's, at 320 px so a stretched clock stays sharp, from Ubuntu Sans and Ubuntu Sans Mono (`--clock=NAME:WEIGHT[:WIDTH[:SIZE]]`). `clock-hd-serif` is **DejaVu Serif Bold**, under the DejaVu fonts licence (a Bitstream Vera derivative, free to use and redistribute): see `LICENCE-dejavu.txt`.
