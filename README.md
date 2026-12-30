![R3Configurator](res/title.png)

R3Configurator edits PlayStation 2 boot and menu settings on the console for FreeMCBoot, FreeHDBoot, OSDMenu, HOSDMenu, OSDMenu MBR, PS2BBL and PSXBBL.  
This is the modern replacement to FMCB Configurator


## Running

Launch `r3configurator.elf` from your preferred loader. The executable contains the UI, translations, font, graphics and IOP modules. The SAS icon files and `title.cfg` are optional for standalone use.

R3Configurator reads `r3configurator.cnf` next to the ELF.

Hold **SELECT** from launch until the splash appears to expose PSX and HDD choices regardless of ROM detection. The `show_*` settings still apply.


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


## Editing paths and arguments

OSDMenu, HOSDMenu and OSDMenu MBR share arguments across the fallback paths of each entry or launch key. PS2BBL and PSXBBL keep arguments with each individual path. Select an empty row to add a path or argument. Press **Square** for the actions shown in the footer, or **Triangle** to enable or disable the selected item.

Editing an existing `-gsm=` argument opens the video mode and compatibility choices. **Off** disables the argument and keeps its last value.

## NHDDL launch arguments

For an `NHDDL.ELF` entry, the argument picker follows the [NHDDL rewrite](https://github.com/pcm720/nhddl/tree/rewrite). Add one `-device=` argument per device. UDPFS can run alongside SMB or NFS. Enable only one of SMB and NFS. Existing legacy arguments stay in the file until you change or remove them.

Adding a network device offers **Edit network settings?**. To reopen the prompt, edit the argument. In PS2BBL and PSXBBL, confirm the selected preset again. Choose the NHDDL folder if several launch paths are possible. The file list shows which files exist and includes only inserted memory cards.

- `ipconfig.cnf` beside NHDDL holds the PS2 IP address, subnet mask and gateway. Set `ip=dhcp` to force DHCP. Leave `ip=` blank to try the memory card first and use DHCP if no IP address is found.
- For UDPFS, SMB and NFS, NHDDL fills missing IP settings from the first readable `SYS-CONF/IPCONFIG.DAT` on mc0 or mc1, in that order. This shared file requires three static IPv4 values for the address, subnet mask and gateway.
- `smb.cnf` holds the server IP, username, password and share name. The password is masked on screen and stored in plain text.
- `nfs.cnf` holds the server IP, export path and optional numeric user and group IDs.

**Start** saves only the open network file. **Back** offers to save or discard edits. Save the launcher configuration separately to keep the argument.

## Customization

The [sample settings](r3configurator.cnf) list application visibility, button mapping and RGB colors. Video modes are `auto`, `ntsc`, `pal` and `480p`. Keyboard layouts are `qwerty`, `qwertz`, `azerty`, `abnt`, `dvorak` and `abc`. Settings take effect while editing. Discard restores the saved settings.

Use `default_language` with `en`, `de`, `es`, `fr`, `pl` or `pt`. To override text, place a UTF-8 `strings.lang` file next to the ELF using [the English catalog](res/lang/en.lang) as a template. Each line contains a key, an equals sign and text. Missing entries use the built-in translation. A local `font.ttf` can replace the bundled font. The glyph atlas covers basic Latin, Latin-1 and Latin Extended-A.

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
- `-DSAS_TITLE_VERSION=...` overrides the version in both `title.cfg` and `APPINFO.PBT`.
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

## Credits and license

Based on [pcm720's OSDMenu Configurator](https://github.com/pcm720/OSDMenu-Configurator), extended by R3Z3N/Saildot4k. Thanks to VizoR for Spanish and nuno for Portuguese, GhosttownUS for PSX testing and Berion for graphics and UI layout help.

See [OSDMenu](https://github.com/pcm720/OSDMenu) and [PS2BBL Extended](https://github.com/saildot4k/PlayStation2-Basic-BootLoader-Extended) for loader documentation.

Distributed under [GPL-3.0](LICENSE). See the [font license](res/font/LICENSE) for the bundled typeface.

Portions of this software are copyright © 2026 The FreeType Project (https://freetype.org). All rights reserved.
