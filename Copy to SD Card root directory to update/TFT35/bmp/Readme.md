K40 custom UI assets
====================

Install all BMP files in this folder in `TFT35/bmp` on the SD card.

Asset naming convention
-----------------------

- `00_` identifies shared/main resources. `I` identifies status and information tiles/labels; `P` identifies shared panels; `B` identifies main/menu buttons.
- `01_` HOME, `02_` JOG, `03_` ORIGIN, `04_` AIR, `05_` TEST LASER, `06_` FOCUS, `07_` LENS SETUP, `08_` THICKNESS.
- `T` identifies a scene title (for example `02_T_Title.bmp`).
- `B` identifies a button.
- `P` identifies a panel.
- `I` identifies an information/status/axis-label asset.
- `K40Logo.bmp` is the logo asset and retains this exact name.

Scene-specific panels, buttons, titles and labels use their scene prefix. Shared
components and position labels use `00_`. BMPs are 24-bit RGB on the SD card
and are decoded to RGB565 in the external SPI Flash.

Scene title assets
------------------

- `01_T_Title.bmp` — HOME
- `02_T_Title.bmp` — JOG
- `03_T_Title.bmp` — ORIGIN
- `04_T_Title.bmp` — AIR / EXHAUST
- `05_T_Title.bmp` — TEST LASER
- `06_T_Title.bmp` — FOCUS
- `07_T_Title.bmp` — LENS SETUP
- `08_T_Title.bmp` — MATERIAL THICKNESS

All titles share the supplied bold italic pale-blue/white lettering style. The
external blue halo was removed; the canvas background exactly matches the
primitive scene background (`#00070D`, RGB565 `0x0021`). The original canvas
sizes, Flash addresses and screen positions are unchanged. See
`Documentation/TITLE_ASSETS_STANDARDIZATION.md` and
`Documentation/Scene_Asset_Previews/standardized_titles_contact.png`.

JOG STEP panel and arrows
-------------------------

- `02_P_StepPanel.bmp` restores the original right-hand STEP/Continuous panel
  cropped from the original `02_JOG.bmp` scene. The dynamic STEP/Continuous
  OFF/ON buttons are drawn on top at their original screen coordinates.
- The six direction-arrow OFF/ON pairs are `02_B_Xminus_*`, `02_B_Xplus_*`,
  `02_B_Yminus_*`, `02_B_Yplus_*`, `02_B_Zminus_*` and `02_B_Zplus_*`. Their
  external canvas background is the exact RGB equivalent `#00070D` of the
  primitive scene background RGB565 `0x0021`. Original arrow colours/glow are
  preserved; former screen-gradient pixels and intersecting neighbour-label
  fragments are removed.
- Axis labels are independent `02_I_*Label.bmp` assets. They are drawn after
  the relevant arrow on initial rendering and touch-feedback redraws.

ORIGIN WPos panel
-----------------

ORIGIN reuses the exact `00_P_CoordinatesBox.bmp` panel for both MPos and WPos.
The separate `00_I_WPos.bmp` is drawn over the panel at the WPos position.
The former WPos-only panel crop is retained in Documentation as a reference
only and is not loaded.

EXIT button behavior
--------------------

`00_B_ExitBlue.bmp` and `00_B_ExitYellow.bmp` are loaded by the firmware. The
replacement artwork is 115x38 and is centered vertically in the unchanged
115x59 touch area. EXIT is blue at rest, yellow while pressed and for 500 ms
after release; the scene exits when that feedback interval ends. `00_B_ExitDis.bmp`
is shown while Material Test framing is active; the EXIT touch is disabled during
that interval. The `*Dis.bmp` variants are the disabled-state artwork used while
framing is in progress.

The source code loads BMPs by basename from `TFT35/bmp`; keep filenames exactly
as listed and update the loader table and Flash address map together when
changing assets.


MAIN standardized navigation buttons
-------------------------------------

The seven main navigation assets use the standardized originals supplied in
`MAIN_MAIN_JOB_grafica_standardizzata.zip` under
`02_MAIN_ICONS/02_STANDARDIZED`. They are installed under the existing firmware
loader basenames (`00_B_*.bmp`) so the SD update naming convention remains
unchanged. The six standard buttons are exactly 114x60 (20,694-byte BMPs);
STOP is exactly 232x60 (41,814 bytes). No resampling or recompression is
applied. Their draw positions and touch rectangles follow the standardized
grid: x=6/124/242/360, y=160/225; STOP starts at (242,225) and spans 232x60.
See `Documentation/MAIN_STANDARDIZED_ICONS_INTEGRATION.md`.


MAIN 2 overlay buttons
----------------------

MAIN 2 is an alternate icon configuration drawn over the same MAIN screen.
Touching the logo switches between MAIN 1 (the original navigation buttons)
and MAIN 2 (the shared `00_B_*` overlay buttons). The layout, coordinates,
coordinate panel, status areas and STOP button remain the same; STOP is never
covered or disabled by the swap.

The following ten shared button BMPs are loaded into external SPI Flash:

- `00_B_TestMat.bmp`
- `00_B_JOB.bmp`
- `00_B_LASER_MONITOR.bmp`
- `00_B_CABIN_LIGHT_OFF.bmp`
- `00_B_CABIN_LIGHT_ON.bmp`
- `00_B_HOLD_YELLOW.bmp`
- `00_B_CYCLE_START_GREEN.bmp`
- `00_B_UNLOCK_GREEN.bmp`
- `00_B_LOCK_RED.bmp`
- `00_B_LOCK_YELLOW.bmp`

All ten are exactly 114x60 pixels, RGB 24-bit, 20,694 bytes. LOCK/UNLOCK
source art was placed on a 114x60 canvas without stretching the padlock.

MAIN 2 dynamic behavior:

- HOLD sends the GRBL real-time Feed Hold byte `!`; when the controller reports
  `Hold`, the same button cell displays CYCLE START, which sends `~` to resume.
- UNLOCK sends `$X` only when a fresh controller status reports `Alarm`.
  The green open-lock asset is shown when the controller is connected and not
  in Alarm. While Alarm (or no fresh status) is present, LOCK alternates red
  for 750 ms and yellow for 250 ms.
- CABIN LIGHT sends `M64 P0` to turn output P0 on and `M65 P0` to turn it off.
  Its icon changes only after the controller returns a successful `ok`.
- FREE, JOB and LASER MONITOR are installed as visual controls, but their
  navigation/command mapping is intentionally left unbound until those
  functions are specified in the firmware requirements. They do not invoke
  another screen or command speculatively.
- MAIN 1 touch dispatch remains the original navigation behavior. A dedicated
  `main2Active` flag selects the active dispatch table.

Axis feed-rate settings
-----------------------

At controller startup/reconnection, the monitor queries `$110`, `$111` and
`$112` (X/Y/Z maximum feed rate, mm/min), followed by `$130`, `$131` and
`$132` (axis travel). Results are parsed and cached independently. Queries
are serialized through the existing GRBL command manager and retried on
missing/error responses.
