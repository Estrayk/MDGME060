# MDGME060 development

- Current version: 1.91. Author: Estrayk. Preserve author README and credits.
- Build/link with -m68060 -mtune=68060 -msoft-float. No -m68881 or MMU dependency.
- Engines: -O3 -mno-bitfield. Shared GUI/AHI: -O2.
- libnix soft-float uses OS mathieee libraries. Actual no-FPU/no-MMU hardware
  execution is unvalidated; do not claim otherwise without hardware tests.
- Keep Topaz8 UI and By Estrayk window title.
- Selected MD core: asm060ym (non-LFO YM assembly, C FIR); other cores claude060.
- Prioritize audio continuity and exact output. CPU Load is generation-only.
- Scopes retain cooperative scheduling, 64x32 plots, visual2x MD/Neo only.
- Preserve both supplied Workbench icons exactly.
- Uploader estrayk33.gmail.com intentionally uses a dot. No sound-card brands.
- Historical releases and experimental history are backed up locally, not
  published here. Keep only the current distribution under dist.
