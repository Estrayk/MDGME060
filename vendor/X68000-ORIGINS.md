# X68000 backend origins

libvgm snapshot c5c03a2c2514d38d2ab7b7e8dbd021af0b8292cb, downloaded
2026-11-15 from https://github.com/ValleyBell/libvgm . The original cores and
headers/logger are retained; their full source notices are retained.
- YM2151: Jarek Burczynski, Ernesto Corvi, GPL-2.0-or-later.
- MSM6258: Barry Rodewald, BSD-3-Clause.

The original MIT-licensed files in src/x68_* are adapters. x68_ym.c and
x68_oki.c include the corresponding upstream C file to expose a small API
without reducing synthesis precision. x68_engine.cpp reads a bounded VGM command
profile, dispatches MSM6258 streams, mixes audio and preserves VGM loops.
There are no per-sample hooks or allocations for activity indicators.

FM is synthesized at the selected output rate. The MSM6258 runs at its own
clock/divider; native decoded samples are held between output samples.
This first test uses sample-hold conversion, not a reconstruction FIR filter.
Stream delivery and decoder clock events are quantized to output sample
boundaries. No claim of bit identity to libvgm's complete resampling pipeline
or to original hardware is made. Compare by listening on real hardware.
Relative chip levels follow libvgm's defaults (YM2151 0x100, MSM6258 0x1c0)
with fixed headroom before signed 16-bit clipping. No floating point occurs
in our render scheduler/mixer; core initialization uses OS math libraries.

Original MDGME060-OPL and stable 1.1.1 packages are preserved separately.

## Accepted alignment/O3 integration (15-Nov-2026)
The active YM2151 source is ym2151_align.c, derived from the preserved
ym2151.c with exact PM-increment caching, equivalent sine indexing and
private operator-member reordering. Target stride stays 124 bytes; TL,
volume and decay-limit offsets are 72/76/80 instead of 74/78/84. Its flags
are O3; MSM6258 and the optimized X68000 scheduler also use O3. MD/OPL2 and
shared AHI retain O2. The standalone candidate measured 1.19x/83.9% on real
060 with Vampire Killer at 22050 Hz. The rejected LFO table and ASM envelope
implementation are not included in this GUI build. No CPU emulation is used.

## 1.3.4 selected compact YM2151 engine
The active glue now includes ym2151_fable.c with OPT_ALIGNTAB, OPT_TLSHIFT2
and OPT_EG, derived from the user-supplied Claude Fable prototype. Tables
are aligned at initialization using padded union storage (HUNK static
alignment is limited to 8 bytes). Compact identities are checked against
the platform-generated original tables before playback. Full tables remain
for initialization/checking; hot lookup data is 1.5 KiB. Envelope masks are
refreshed after writes, transitions, reset and CSM. No LFO or ASM experiment
is included. GPL-2.0-or-later original notices are preserved.
Selected real-060 result: 1.49x / 67.1%, base 1.20x / 83.1%, Vampire Killer
22050 Hz. GUI/AHI validation of this integration remains pending.
