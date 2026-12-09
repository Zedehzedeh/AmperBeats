# Credits

- **fm1-base** by Charles Vestal and contributors (MPL-2.0), in `base/`: the platform AmperBeats runs on.
  Its own credits and the origin of each part are in `base/CREDITS.md` and `base/LICENSING.md`.
- **felucca-bsp** (MPL-2.0), from **Felucca** by Leo Kuroshita (Hügelton Instruments), in `base/bsp/`.
- **JieLi AC79 SDK** files that every FM-1 package needs (`uboot.boot`, `cfg_tool.bin`, `eq_cfg_hw.bin`),
  Copyright (c) Zhuhai Jieli Technology Co., Ltd., Apache-2.0 (`base/LICENSES/Apache-2.0.txt`). They are read from
  the SDK when building and are part of the released package; they are not in this repository.
- **AmperBeats** (`app/`, `werkstatt/`, `tools/`): Ambrosius Amper, MPL-2.0. The built-in test sounds are
  synthesised by `tools/gen_samples.py`.
