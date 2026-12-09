### how to update firmware
copy [these files](https://github.com/Msq001/BIGTREETECH-TFT35-V1.2/tree/master/firmware/Copy%20to%20SD%20Card%20root%20directory%20to%20update) to SD Card root directory

The structure of the files in SD Card should be as follows
![firmware](https://user-images.githubusercontent.com/25599056/56635835-8cd04680-6699-11e9-8686-bc805a7f1060.jpg)


- the **.bin** file is the firmware of BIGTREETECH TFT35, this file needs to be updated every time for update function
- the **bmp** folder contains the icons, If you want to customize icons, see [here](https://github.com/bigtreetech/BIGTREETECH-TFT35-V1.2/blob/master/TFT%2035%20screen%20customize.pdf), and update the folder by SD Card (don't need update every time)
- the **font** folder contains only the 12x24 ASCII bitmap font (`byte.fon`).
- the **gcode** folder contains the five bundled JOB examples. On startup, the TFT copies them to a reserved area of the W25Q64 SPI Flash; the import is CRC-checked and is skipped on later boots when the files are unchanged.
- This firmware build uses English-only UI strings and ASCII-only SD-card file and folder names. Long file names remain enabled, but non-ASCII characters are not supported.


TEST LASER scene (WP13)
-----------------------
- The scene background is drawn directly by the firmware using RGB565 `0x0021`; no full-screen scene background BMP is loaded.
- Selectors and FIRE states are loaded from the accompanying 05_B_*.bmp files.
- Power levels use S=50, S=100 and S=150 for S-max=1000.
- FIRE requires one power and one duration selection, then a continuous 2-second press.
- The TFT transmits M3 Sxx, controller-side G4 Pseconds, then M5 as one UART burst.
- A 5-second re-arm delay follows the selected pulse duration; FIRE must be released.
- This firmware package has not been compiled or tested on the physical TFT/controller.


## K40 English-only cleanup

- Removed the unused language packs and fixed the UI string table to English.
- Removed GBK font and Unicode/OEM conversion assets; only `font/byte.fon` is required.
- FatFs remains configured for long file names. Its project-specific code-page 437 converter accepts ASCII only and rejects extended characters.
- Legacy text popups and reminder notifications are not part of this interface. Controller errors and alarms remain handled internally and are available through diagnostics.
- Unsupported non-ASCII bytes received for display are rendered as `?`.

The source files passed a host GCC syntax-only check. This is not an ARM/PlatformIO firmware build and does not replace testing on the TFT and FluidNC controller.


## BMP asset naming — final Phase 5

- Shared/main resources use the `00_` prefix. Scene resources use `01_` HOME, `02_` JOG, `03_` ORIGIN, `04_` AIR, `05_` TEST LASER, `06_` FOCUS, `07_` LENS SETUP and `08_` THICKNESS.
- `T` identifies scene titles, `B` buttons, `P` panels and `I` status/information tiles or labels. `K40Logo.bmp` retains its exact name.
- `00_B_ExitBlue.bmp` and `00_B_ExitYellow.bmp` are loaded by the firmware. The artwork is 115x38 and is centered in the unchanged 115x59 touch area. EXIT is blue at rest, yellow while pressed and for 500 ms after release; the scene exits when the feedback interval ends.
- `00_B_ExitDis.bmp`, `09_B_CutDis.bmp`, `09_B_EngraveDis.bmp`, `09_B_StartJobDis.bmp` and `10_B_PreviewBackDis.bmp` are disabled-state artwork displayed while framing is active.
- See `TFT35/bmp/Readme.md` and `Documentation/BMP_ASSET_RENAME_MAP_PHASE4.md` for the full convention and rename report.


## K40 custom UI asset naming

Install every BMP in `TFT35/bmp` to the same path on the SD card. The filename prefix `00_` is shared/main; `01_` through `08_` identify HOME, JOG, ORIGIN, AIR, TEST LASER, FOCUS, LENS SETUP and THICKNESS. `T` marks scene titles, `B` buttons, `P` panels and `I` information/status/labels. `K40Logo.bmp` is the logo asset. See `TFT35/bmp/Readme.md` for the full naming and EXIT behavior.


## Scene title assets

All eight scenes use individually named `T` title BMPs (`01_T_Title.bmp` through
`08_T_Title.bmp`). The titles use a common bold italic lettering treatment with
the external blue halo removed. The `08_THICKNESS` title reads `MATERIAL
THICKNESS`. See `Documentation/TITLE_ASSETS_STANDARDIZATION.md`.

## MAIN standardized navigation icons

The MAIN HOME/JOG/ORIGIN/FOCUS/TEST LASER/AIR-EXHAUST buttons use the
standardized 114x60 BMPs (20,694 bytes each); STOP uses the standardized
232x60 BMP (41,814 bytes). The firmware draw positions and touch areas follow
the standardized MAIN grid. See `Documentation/MAIN_STANDARDIZED_ICONS_INTEGRATION.md`.


## MAIN 1 / MAIN 2 icon overlay

The logo touch area swaps between two button configurations on the same MAIN
screen. MAIN 1 keeps the original WP17 navigation handlers. MAIN 2 draws the
shared `00_B_*` overlay icons into the exact same six standardized button
cells; the screen chrome, coordinate display, settings target and STOP button
remain shared. A dedicated `main2Active` flag separates touch dispatch.

MAIN 2 uses this top-row order:
- CABIN LIGHT (P0 toggle), AIR/EXHAUST, JOB, MATERIAL TEST.
- CABIN LIGHT uses the same stateful OFF/ON icon and `M64 P0` (on) / `M65 P0`
  (off) command as the CABIN LIGHT button on MAIN 1.
- AIR/EXHAUST opens the existing Air/Fume control page.
- JOB remains a visual control until its page/action is implemented.
- MATERIAL TEST opens the Material Test page.

The lower row retains HOLD/CYCLE START and LOCK/UNLOCK. LOCK sends `$X` only
when a fresh controller status reports Alarm; startup recovery also retains its
existing `$X` handling. The cabin-light icon changes only after a successful
controller acknowledgement.

## Controller axis feed rates

The startup/reconnection monitor now reads `$110`, `$111`, `$112` (X/Y/Z max
feed rates in mm/min) in addition to `$130`, `$131`, `$132` (axis travel).
The six settings are queried sequentially through the existing GRBL command
manager. Host parser tests cover the new feed-rate values.


## JOB — MEMORY FLASH sample library

The JOB browser opens with two sources: **MEMORY FLASH** and **SD CARD**. MEMORY FLASH is a read-only library stored in the TFT's W25Q64 SPI Flash and contains:

- `Ruler_Scale_100mm.nc`
- `Gear_20T_Plywood.nc`
- `Leather_Focus_Ramp.nc`
- `Target_Bullseye_80mm.nc`
- `Circle_Flange_60mm.nc`

The update loader imports these files from `TFT35/gcode` to the reserved SPI Flash range `0x525000..0x537FFF`. It writes a directory header only after all file data has been written and verified. CRC checks avoid reprogramming the sample library on every startup. SD CARD remains the normal FatFs browser and is independent of MEMORY FLASH.
