![R3Configurator](res/title.png)

R3Configurator edits PlayStation 2 boot and menu settings on the console for FreeMCBoot, FreeHDBoot, OSDMenu, HOSDMenu, OSDMenu MBR, PS2BBL and PSXBBL.  
This is the modern replacement to FMCB Configurator


## Running

Launch `r3configurator.elf` from your preferred loader. The executable contains the UI, translations, font, graphics and IOP modules. The SAS icon files and `title.cfg` are optional for standalone use.

R3Configurator reads `r3configurator.cnf` next to the ELF.

Edits stay in RAM until you save. Saving writes directly to the selected file and verifies its contents. If a write stops partway through, R3Configurator tries to restore the previous contents from RAM. A power loss during saving can leave an incomplete file.

Hold **SELECT** from launch until the splash appears to expose PSX and HDD choices regardless of ROM detection. The `show_*` settings still apply.

Choose an application, then a device and file if prompted. Empty memory card slots are hidden. When only one device is available, the editor skips the device list. If the file is missing, R3Configurator opens defaults in memory. **START** saves to the selected location and creates the directory if needed. The **Saved** message closes automatically after two seconds. Backing out with unsaved changes offers Save, Discard and Cancel.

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


## Customization

The [sample settings](r3configurator.cnf) list application visibility, button mapping and RGB colors. Video modes are `auto`, `ntsc`, `pal` and `480p`. Keyboard layouts are `qwerty`, `qwertz`, `azerty`, `abnt`, `dvorak` and `abc`. Settings take effect while editing. Discard restores the saved settings.

Use `default_language` with `en`, `de`, `es`, `fr`, `pl` or `pt`. To override text, place a UTF-8 `strings.lang` file next to the ELF using [the English catalog](res/lang/en.lang) as a template. Each line contains a key, an equals sign and text. Missing entries use the built-in translation. An override disables language cycling. A local `font.ttf` can replace the bundled font. The glyph atlas covers basic Latin, Latin-1 and Latin Extended-A.

Previous `strings.lua` overrides need conversion to `strings.lang`. No scripts are executed.

## Building

Use a PS2DEV environment containing the EE C++ compiler, PS2SDK, gsKit, bin2c and ps2-packer. The host needs CMake 3.18 or newer, a native C++17 compiler, libpng development files (`libpng-dev` on Alpine or Debian), and Python 3 with FontTools (`python3 -m pip install fonttools`). The [build workflow](.github/workflows/build.yml) uses the PS2 homebrew container. The MMCE module is bundled under `modules/`.

To replace artwork, update the PNG in `res/` or `res/buttons/` and rebuild. Keep the original filename and dimensions. The host converts changed images to GS textures in the build directory, including the scaled button icons. The PS2 ELF embeds those pixels and links neither libpng nor zlib.

CMake fetches FreeType 2.15.0 on first configure and builds the TrueType driver, SFNT support and grayscale renderer. For an offline build, pass `-DFETCHCONTENT_SOURCE_DIR_FREETYPE=/absolute/path/to/freetype-2.15.0` pointing to the unpacked source. The build embeds a subset of DejaVu Sans and preserves the original font. External `font.ttf` overrides should be static TrueType fonts with Unicode mapping and scalable outlines.

```sh
cmake -S . -B build
cmake --build build --parallel 4
```

The packed ELF and SAS files go to `release/`. The unpacked executable is `build/r3configurator_unc.elf`. For a clean package after switching from an older build, choose a fresh output directory with `-DOUTDIR=release_native`.

By default, CMake compiles and links the PS2 application with `-Os -flto` before running PS2-Packer. GitHub Actions uses this profile for normal artifacts, nightlies and tagged releases.

- `-DAPP_VERSION_OVERRIDE=...` sets the displayed version and default SAS version.
- `-DSAS_TITLE_VERSION=...` overrides only the SAS version.
- `-DPOWERPC_UART=ON` enables Deckard UART output.
- `-DENABLE_DEBUG=ON` or `-DCMAKE_BUILD_TYPE=Debug` builds the application with `-O2`, disables LTO and keeps C++ name demangling for fatal diagnostics. In GitHub Actions, choose **Run workflow** and check **Debug build** to produce a debug artifact. Debug runs skip release publishing.

Run `sh tests/run.sh` with a host C++17 compiler to test configuration parsing, save recovery, controller input, animation timing and editor navigation against simulated devices. Test graphics output, IOP modules and physical storage on a PS2.

## Release packages

The [build workflow](.github/workflows/build.yml) attaches `SYS_R3CONFIGURATOR.zip` and `SYS_R3CONFIGURATOR.psu` to nightly builds and drafts for pushed `v*` tags. Publishing a release from GitHub also builds and uploads any missing packages. Existing assets are left in place.

For a local release, run these commands after building with Python 3.9 or newer available. Replace `release` with your output directory if you set `OUTDIR`.

```sh
python3 tools/package.py release
python3 tests/check_packages.py release
```

The ZIP includes the sample `r3configurator.cnf`. The PSU omits the sample so it does not supply replacement settings. The packer writes the SAS ordering timestamp directly into the memory-card records, independent of the build machine's time zone. It matches the Windows packer's UTC directory time (`2098-12-21 14:31:10`) and Pacific file time (`2098-12-21 06:31:10`). The release date in `title.cfg` remains the build date.


## Credits and license

Based on [pcm720's OSDMenu Configurator](https://github.com/pcm720/OSDMenu-Configurator), extended by R3Z3N/Saildot4k. Thanks to VizoR for Spanish and nuno for Portuguese, GhosttownUS for PSX testing and Berion for graphics and UI layout help.

See [OSDMenu](https://github.com/pcm720/OSDMenu) and [PS2BBL Extended](https://github.com/saildot4k/PlayStation2-Basic-BootLoader-Extended) for loader documentation.

Distributed under [GPL-3.0](LICENSE). See the [font license](res/font/LICENSE) for the bundled typeface.

Portions of this software are copyright © 2026 The FreeType Project (https://freetype.org). All rights reserved.
