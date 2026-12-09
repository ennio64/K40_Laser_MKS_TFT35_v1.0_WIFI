# CP34 — BYTE.FON embedded in firmware

Baseline: `K40_MKS_TFT35_CHECKPOINT_33_FINAL_CLEANUP.zip` (CP33), extracted without modifying the original archive.

## Changes

- Added `K40_Integration/User/API/UI/ByteFont.h` with the original `byte.fon` payload as `static const uint8_t K40_ByteFont[7488]`.
- `GUI.c` now obtains each 12x24 glyph from the embedded array. The original 36-byte glyph layout, ASCII index (`ch * 36`), MSB-first column rendering, colors, coordinates and draw mode are retained. Non-ASCII input continues to use `?`.
- Added `K40_GUI_CopyByteGlyph()` and changed `MaterialTestJob.c` to use the same embedded source instead of reading `BYTE_ADDR`.
- Removed the `byte.fon` SD update scan and the font erase/write/readback path from `boot.c`.
- SPI usage metadata retains its legacy `fontBytes` field to read old records compatibly, but loads report BMP bytes only; migration clears the legacy font count and new records write `fontBytes = 0`.
- Removed the active `FONT` update flag/path and obsolete `BYTE_ADDR`/`WORD_ADDR` definitions. BMP and G-code update paths are retained.
- The original SD asset file and `TFT35/bmp/` structure are not modified.

## Static verification performed

- Original `byte.fon`: 7,488 bytes; SHA-256 `4c5f7dd177a7a390c8612792cd87a30e3ffec89696451e328266abf97403635f`.
- Parsed embedded array: exactly 7,488 bytes; byte-for-byte identical to original; SHA-256 matches.
- No active references remain to `BYTE_ADDR`, `FONT_ROOT_DIR`, `updateFont()`, `g_spiFlashFontUsedBytes`, or `(result & FONT)`.
- Main character renderer contains no W25Q64 read. Material Test glyph acquisition also uses the embedded accessor.
- `scanUpdateFile()` scans BMP and G-code only; BMP decode/update and W25Q64 calls remain.
- `source-files.txt`: 114 entries; all 114 referenced files exist. `GUI.c` remains in the manifest. `ByteFont.h` is included locally by `GUI.c`, so it does not require a separate compilation unit or manifest source entry.
- ZIP integrity and original CP33 archive preservation checked.

## Verification limits

- Static source and payload checks only.
- Target PlatformIO/ARM toolchain is not installed in this execution environment; no firmware compilation, linker map, RAM/Flash report, or final binary-size comparison was produced.
- No TFT35 / K40 hardware test was performed. Hardware verification remains required.

## Files changed

- `K40_Integration/User/API/UI/ByteFont.h` (new)
- `K40_Integration/User/API/UI/GUI.c`
- `K40_Integration/User/API/UI/GUI.h`
- `K40_Integration/User/Menu/MaterialTestJob.c`
- `K40_Integration/User/API/boot.c`
- `K40_Integration/User/API/boot.h`
- `K40_Integration/User/includes.h`
- `BUILD_STATUS.md`
