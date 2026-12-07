# MDGME060 1.91

VGM Amiga Player by Estrayk for AmigaOS 3.x and MC68060, using AHI.

This repository contains the current version only.

- Mega Drive / Genesis: YM2612 + PSG, GME/Gens with 68060 assembly.
- OPL2: YM3812; D00, RAD 1.0, HSC and supported VGM/VGZ.
- X68000: YM2151 + MSM6258.
- Neo Geo: YM2610 FM, SSG and ADPCM-A/B.
- Topaz 8 GadTools GUI, playlist, volume and optional stereo scopes.
- Switchable Paula filter bypassed at startup and after opening AHI.

## Download

- [Current player package](dist/MDGME060-1.91.zip)
- [Aminet README: usage and credits](MDGME060.readme)
- [Release notes](RELEASE-1.91.txt)

GitHub's Code > Download ZIP downloads the corresponding source.

## Build

Use the AmigaPorts m68k-amigaos GCC toolchain:

```powershell
./build.ps1 -Toolchain C:/path/to/amiga-toolchain
```

Compile and link: `-m68060 -mtune=68060 -msoft-float`.
Engines use `-O3 -mno-bitfield`; shared GUI/AHI uses `-O2`.
The selected Mega Drive core is `asm060ym` (YM assembly, C FIR).
OPL2, X68000 and Neo Geo select the Claude060 cores by default.
Reference cores and standalone comparison tools remain in source for testing.

```powershell
./tests/build-clean-host.ps1 -HostCompiler C:/path/to/g++.exe
./tests/check-volume.ps1 -HostCompiler C:/path/to/g++.exe
```

No-FPU/no-MMU hardware execution remains unvalidated. The libnix soft-float
route uses AmigaOS mathieee libraries. Hardware filter testing remains pending.
CPU Load measures synthesis, not whole-system CPU or oscilloscope cost.
The inherited Neo Geo Metal Slug restart limitation remains documented.

## Credits and licenses

Player and Amiga integration: Estrayk, with Codex/OpenAI and Claude/Anthropic.
Original emulation models, tables and notices retain their authors and licenses.
See the [full credits](MDGME060.readme), COPYING.GPL, COPYING.LGPL, LICENSE*
and source notices. The combined player is GPL-2.0-or-later; individual
components retain their stated licenses.
