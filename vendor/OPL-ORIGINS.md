# Sources and local modifications

AdPlug 2.4: https://github.com/adplug/adplug
Tag commit e491e382479ed2246f124c96c70d94561dce59b9.
Only the D00 replayer, common interfaces, FMOPL, Nuked and necessary base code
are included. Original copyright notices and LGPL license are preserved.
`src/adplug_glue.cpp` defines a null database pointer; the all-format factory
and database scanning are deliberately not linked.

Local AdPlug changes (2026-11-15):
- d00.cpp: subtract the 0x6b wrapper from the owned payload size for reheadered
  legacy songs, avoiding uninitialized trailing bytes being treated as data.
- d00.cpp/h: bound command-only cycles to 65536 commands per update and expose
  the failure to the caller. This is a malformed-input guard, not a complete
  validator for every possible damaged file.

FMOPL is the LGPL-relicensed fork of Tatsuyuki Satoh's classic core bundled
with AdPlug. It is not a separately fetched modern MAME core.
Nuked is exactly the bundled AdPlug 2.4 source, under its original LGPL notices.
No interpolation/precision/table reductions are made to either emulator.

libbinio: https://github.com/adplug/libbinio
Snapshot 3baed731da6b44883c6820132fb1d2a44abc0939.
The binary I/O and file classes are included. binio.h is generated from the
bundled binio.h.in with string=1, iostream=0, ISO=1, math=0, Int=long long,
Float=double. Local fix: binio.cpp uses #if BINIO_WITH_MATH consistently,
instead of one #ifdef that mistakenly includes disabled conversion code.

Original integration and copied MDGME060 AHI/keyboard code use the MIT license
at the project root. See ReadMe.txt for credits and build/relink instructions.

## 0.2 additions

Added AdPlug 2.4 RAD and HSC replayers; RAD accepts 1.0/OPL2 only. The bundled
RAD code retains its original attribution to the public-domain Reality player.
Nuked is no longer linked; its original sources are reference only.
No IMF, CMF, DRO or A2M/A2T readers are included in the active build.

HSC local fixes: initialize channel/frequency state at rewind; zero unused
pattern storage and read both bytes of every actual pattern note instead of
only half of the maximum pattern array; reject invalid instrument indexes.
The FMOPL adapter resets LFO counters for reproducible song restarts.

The native VGM/VGZ reader and integer timebase adapter in src/ are original MIT
code based on the published VGM command specification, not AdPlug's VGM parser.
https://vgmrips.theclassicgamer.net/VGM_Specification
zlib 1.3.1 comes from the existing MDGME060 vendor tree, unmodified, under its
zlib license (vendor/zlib/LICENSE). It is used for transparent gzip input only.
