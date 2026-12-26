![R3Configurator](res/title.png)

R3Configurator edits PlayStation 2 boot and menu settings on the console. The native C++17 application uses PS2SDK for system services, fileXio and libmc for storage, libpad and librm for input, and gsKit, FreeType and libpng for the interface.

## Running

Launch `r3configurator.elf` from your preferred loader. The executable contains the UI, translations, font, graphics and IOP modules. The SAS icon files and `title.cfg` are optional for standalone use.

R3Configurator reads `r3configurator.cnf` next to the ELF before showing the splash. When the selected mode differs from the console's native PAL or NTSC mode, the screen stays black for two seconds by default to let the display synchronize. The logo then remains visible for at least two seconds in every video mode. Asset loading counts toward those two seconds. The main menu appears directly after the logo.

Hold **SELECT** from launch until the splash appears to expose PSX and HDD choices regardless of ROM detection. The `show_*` settings still apply.

On the main screen, **Square** opens Settings, **Triangle** shows Credits and **Circle** opens the exit prompt. To edit eGSM, open **OSDMenu**, **HOSDMenu** or **OSDMenu MBR** and choose **OSDGSM.CNF**.

Choose an application, then a device and file if prompted. Empty memory card slots are hidden. When only one device is available, the editor skips the device list. If the file is missing, R3Configurator opens defaults in memory. **START** saves to the selected location and creates the directory if needed. Backing out with unsaved changes offers Save, Discard and Cancel.

| Application | Files and locations |
| --- | --- |
| FreeMCBoot | `FREEMCB.CNF` on USB or in `mc0:/SYS-CONF/` or `mc1:/SYS-CONF/` |
| FreeHDBoot | `FREEHDB.CNF` on USB, either card or `hdd0:__sysconf:pfs:/FMCB/` |
| OSDMenu | `OSDMENU.CNF` in either card's `SYS-CONF` or `xfrom:/osdmenu/` |
| HOSDMenu | `hdd0:__sysconf:pfs:/osdmenu/OSDMENU.CNF` |
| OSDMenu MBR | `OSDMBR.CNF` in the HDD or XFROM `osdmenu` directory |
| PS2BBL / PSXBBL Extended | `PS2BBL.INI` or `PSXBBL.INI` on memory cards, `CONFIG.INI` under `PS2BBL/` on other devices. Choose **Browse CONFIG.INI (CWD)** to browse the selected device. Press **Square** in a directory to create `CONFIG.INI` there. |
| eGSM | `OSDGSM.CNF` on a memory card, HDD or XFROM. Edit defaults and per-title overrides. |
| Settings | `r3configurator.cnf` beside the executable |

In OSDMenu and HOSDMenu, **OSD custom menu options → Browser launcher** controls whether the Browser can launch SAS applications and ELF files. It defaults to On.

The last two rows of **Disc and application launch modifiers** set the DVD Player and ESR launcher ELF paths. [OSDMenu and HOSDMenu](https://github.com/pcm720/OSDMenu/blob/main/patcher/README.md#osdmenucnf) use them for `dvd` entries and discs opened in the Browser. [OSDMenu MBR](https://github.com/pcm720/OSDMenu/blob/main/mbr/README.md) uses them for its `dvd` handler. Press **Triangle** on a configured path to remove the override.

### How files are saved

Opening a file and backing out leaves it untouched. When you save changes, the editor groups settings under comment headings such as `# [Global]`, `# [Auto boot]` and `# [Launch keys]`. Only populated sections appear. Menu items and numbered paths are sorted numerically. **Check hand-edited fallback paths before saving.** OSDMenu tries paths in file order, so give your preferred path the lowest number. Repeated MBR paths keep their order. Unrecognized settings go under `# [Other]`.

The editor preserves commented alternatives, a UTF-8 BOM and LF or CRLF endings. It converts legacy CR-only line breaks to LF on save. For repeated scalar settings, the last active assignment is edited. BBL key names are case-insensitive. Auto boot timers show seconds with millisecond precision. BBL requires at least 500 ms. OSDMenu and HOSDMenu support 200 enabled menu entries and up to 49 bytes for each Browser DVD Player or ESR override.

OSDMenu and HOSDMenu menu items and PS2BBL and PSXBBL launch keys (including Auto boot) need at least one enabled, nonempty path. If none remain, the editor dims the entry and comments out its name on save. Adding or enabling a path restores an automatically disabled name. A second `#` preserves paths and arguments disabled individually while the entire entry is disabled. OSDMenu separators (`$!`) can stay enabled without paths. FreeMCBoot and FreeHDBoot handle path availability themselves.

Test on copies of your files. The editor checks the original contents again before writing and verifies the saved bytes. On updates it first writes a verified `.r3bak` copy beside the original. Leave space for both files. After a failed creation, the editor only removes a partial file it created if the contents match the start of the intended write. If recovery fails or a backup already exists, inspect both files before renaming or removing the backup. Saves are limited to 128 KiB and 4096 line breaks, including section headings.

## Controls

| Input | Action |
| --- | --- |
| D-pad up / down | Navigate |
| Cross / Circle | Confirm / back, reversible in Settings |
| Left / right | Change an option |
| Left stick | Tilt the background logo |
| Right stick left / right | Rotate the logo counterclockwise / clockwise up to 180°. Release to return upright. |
| Right stick up / down | Zoom the background logo out / in |
| L1 / R1 | Cycle languages on the main screen, move list items or adjust numbers by 10 steps |
| L2 / R2 | Adjust numbers by 100 steps |
| Triangle | Reset an option, choose a layout or color preset, or enable and disable an entry |
| Square | Open the list of actions for an entry |
| SELECT | Insert a list item |
| START | Save changes in the editor or finish typing |

Both sticks use a 10% inner deadzone and a 10% outer deadzone in every direction. Input scales linearly from zero at 10% of travel to full strength at 90%.

In FreeMCBoot, FreeHDBoot and BBL, **Auto boot** contains the timer and automatic launch slots. **Launch Keys** lists the 16 controller buttons. Select a slot to edit its path and, for BBL, its arguments. BBL’s **Global** settings include **Edit IRX entries**. Menu entries and MBR boot buttons share arguments across paths. The browser supports memory cards, USB, MMCE, MX4SIO, ATA, APA/PFS and PSX XFROM where applicable. It can insert wildcard paths and PATINFO references. Manual entry is also available.

In OSDMenu or HOSDMenu, open **Edit menu entries**, select an entry and choose **Paths**. In OSDMenu MBR, open **Autoboot and launch keys** and select a key. Press **Cross** to insert the first path or edit the selected path. To add a fallback where supported, press **Square** and choose **Insert**.

Choose **DVD Player / ESR** directly below **Launch disc with overrides** to launch the DVD Player or ESR. The editor displays readable names and saves the corresponding commands, for example `path1_OSDSYS_ITEM_1 = dvd` or `boot_start = dvd`. The optional player and ESR paths are configured separately under **Disc and application launch modifiers**.

Press **Cross** on a number or color to edit individual digits. Use left and right to select a digit, up and down to change it, and **Square** to switch color channels. **Cross** confirms and **Circle** cancels.

On the keyboard, **Triangle** switches between normal and shifted keys, **Square** erases, and **L1/R1** move the cursor. **SELECT** opens the glyph list for OSD cursor text, delimiters and menu entry names. **Square** cycles through colors, symbols and tunables. Press **Cross** to insert a token and **SELECT** to return to typing. The hollow square represents the BEL control byte in the saved file.

## Customization

The [sample settings](r3configurator.cnf) list application visibility, button mapping and RGB colors. Video modes are `auto`, `ntsc`, `pal` and `480p`. Keyboard layouts are `qwerty`, `qwertz`, `azerty`, `abnt`, `dvorak` and `abc`. Settings take effect while editing. Discard restores the saved settings.

Use `default_language` with `en`, `de`, `es`, `fr`, `pl` or `pt`. To override text, place a UTF-8 `strings.lang` file next to the ELF using [the English catalog](res/lang/en.lang) as a template. Each line contains a key, an equals sign and text. Missing entries use the built-in translation. An override disables language cycling. A local `font.ttf` can replace the bundled font. The glyph atlas covers basic Latin, Latin-1 and Latin Extended-A.

**Video mode delay** sets the startup wait in milliseconds (`video_mode_delay = 2000`). Use 0 to skip the extra wait or a value up to 10000 for slower displays. Auto and the console's native mode skip this wait. It applies at the next startup, so changing video modes in Settings does not replay the delay or logo.

Previous `strings.lua` overrides need conversion to `strings.lang`. No scripts are executed.

## Building

Use a PS2DEV environment containing the EE C++ compiler, PS2SDK, gsKit, libpng, zlib, bin2c and ps2-packer. The host needs CMake 3.18 or newer and Python 3 with FontTools (`python3 -m pip install fonttools`). The [build workflow](.github/workflows/build.yml) uses the PS2 homebrew container. The MMCE module is bundled under `modules/`.

CMake fetches FreeType 2.15.0 on first configure and builds the TrueType driver, SFNT support and grayscale renderer. For an offline build, pass `-DFETCHCONTENT_SOURCE_DIR_FREETYPE=/absolute/path/to/freetype-2.15.0` pointing to the unpacked source. The build embeds a subset of DejaVu Sans and preserves the original font. External `font.ttf` overrides should be static TrueType fonts with Unicode mapping and scalable outlines.

```sh
cmake -S . -B build
cmake --build build --parallel 4
```

The packed ELF and SAS files go to `release/`. The unpacked executable is `build/r3configurator_unc.elf`. For a clean package after switching from an older build, choose a fresh output directory with `-DOUTDIR=release_native`.

- `-DAPP_VERSION_OVERRIDE=...` sets the displayed version and default SAS version.
- `-DSAS_TITLE_VERSION=...` overrides only the SAS version.
- `-DPOWERPC_UART=ON` enables Deckard UART output.

Run `sh tests/run.sh` with a host C++17 compiler to test configuration parsing, save recovery, controller input, animation timing and editor navigation against simulated devices. Test graphics output, IOP modules and physical storage on a PS2.

## Release packages

The [build workflow](.github/workflows/build.yml) attaches `SYS_R3CONFIGURATOR.zip` and `SYS_R3CONFIGURATOR.psu` to nightly builds and drafts for pushed `v*` tags. Publishing a release from GitHub also builds and uploads any missing packages. Existing assets are left in place.

For a local release, run these commands after building with Python 3.9 or newer available. Replace `release` with your output directory if you set `OUTDIR`.

```sh
python3 tools/package.py release
python3 tests/check_packages.py release
```

The ZIP includes the sample `r3configurator.cnf`. The PSU omits the sample so it does not supply replacement settings. The packer writes the SAS ordering timestamp directly into the memory-card records, independent of the build machine's time zone. It matches the Windows packer's UTC directory time (`2098-12-21 14:31:10`) and Pacific file time (`2098-12-21 06:31:10`). The release date in `title.cfg` remains the build date.

## Source layout

| Area | Files in `src/` |
| --- | --- |
| Application selection, translations and shared menus | `ui.cpp` |
| Settings, presets, numeric and color input, eGSM | `editor.cpp` |
| Text input, keyboard layouts and glyphs | `keyboard.cpp` |
| Launch keys, menu entries and arguments | `entries.cpp` |
| Device browsing and command labels | `paths.cpp` |
| Configuration defaults, parsing and saves | `schema.cpp`, `config.cpp`, `document.cpp` |
| Rendering, transitions and controller feedback | `display.cpp`, `transition.hpp`, `button.hpp`, `controls.hpp` |
| PS2 hardware and storage | `devices/`, `include/devices/` |

## Credits and license

Based on [pcm720's OSDMenu Configurator](https://github.com/pcm720/OSDMenu-Configurator), extended by R3Z3N. The original Lua version used [Enceladus by Daniel Santos](https://github.com/DanielSant0s/Enceladus). Thanks to VizoR for Spanish and nuno for Portuguese.

See [OSDMenu](https://github.com/pcm720/OSDMenu) and [PS2BBL Extended](https://github.com/saildot4k/PlayStation2-Basic-BootLoader-Extended) for loader documentation.

Distributed under [GPL-3.0](LICENSE). See the [font license](res/font/LICENSE) for the bundled typeface.

Portions of this software are copyright © 2026 The FreeType Project (https://freetype.org). All rights reserved.
