# AmperBeats

**An 8-track sample groovebox for the M-VAVE FM-1, inspired by the Elektron Digitakt.**
By Ambrosius Amper · MPL-2.0 · [Deutsch](README.de.md)

![AmperBeats on the FM-1: sequencer, filter, LFO and compressor](app/docs/img/card.png)

## What it does

- **8 sample tracks**, each with a filter (7 types) and its own envelope, an amp envelope, overdrive, bit reduction,
  reverse and loop playback, start / length / loop point, and an LFO synced to the tempo (9 destinations).
- **Effects:** delay (note values, ping-pong) and reverb as sends, and a master compressor with sidechain.
- **16-step sequencer** with live recording, parameter locks (40 per pattern), trig conditions (probability, A:B,
  1ST, PRE), retrigs with fades, swing, and a length of its own for each track (polyrhythms).
- **16 patterns**, mutes saved per pattern, copy and paste of tracks, also between patterns.
- **Your own samples:** up to 127, 16 or 4 bit, with the Sample Workshop page in Google Chrome. Single cycles are detected,
  looped and tuned.
- **MIDI:** tracks 1–8 on channels 1–8 with the Digitakt's CC numbers, effects on channel 9, auto channel 10.
  The FM-1 is the clock master: it sends MIDI clock, start and stop over USB (each can be switched off).

## Install

> **Google Chrome only.** Installing and the Sample Workshop work only in Google Chrome on the computer.
> Firefox and Safari do not work.

Install it from **[The Firmware Hub](https://thefirmwarehub.com/)** in Google Chrome with the FM-1 connected by
USB. The hub's installer can also put M-VAVE's own firmware back. You install it at your own risk.

## Manuals and tools

On the project page, **[zedehzedeh.github.io/AmperBeats](https://zedehzedeh.github.io/AmperBeats/)**:

- Manual (English, German) and MIDI implementation chart (English, German), as A4 PDFs
- The **Sample Workshop**: put your own samples on the FM-1 (Google Chrome only)

| | |
| --- | --- |
| ![Sequencer](app/docs/img/screen-seq.png) | ![Filter](app/docs/img/screen-flt.png) |
| ![LFO](app/docs/img/screen-lfo.png) | ![Compressor](app/docs/img/screen-cmp.png) |

## Build from source

AmperBeats is built on [fm1-base](https://github.com/charlesvestal/fm1-base) (a git submodule in `base/`).

    git clone --recursive https://github.com/Zedehzedeh/AmperBeats
    cd AmperBeats
    ./build.sh                      # app/build/amperbeats.fwsc
    ./build.sh --release 1.0        # app/build/amperbeats-1.0.fwsc
    sh tests/run_tests.sh           # all checks in the host simulator

The build needs JieLi's Linux toolchain and three files of the AC79 SDK; they are not part of this repository.
`base/tools/get_toolchain.sh` fetches them (see fm1-base's README). Releases are built from source on GitHub
(`.github/workflows/release.yml`). The display language is chosen when building (`app/variant.h`): the published
firmware is in English.

## Credits and licence

AmperBeats is MPL-2.0 (`LICENSE`). It is built on fm1-base by Charles Vestal and its contributors, and on
felucca-bsp, from Felucca by Leo Kuroshita (Hügelton Instruments); see `CREDITS.md`. The 8 built-in test sounds were
synthesised for AmperBeats (`tools/gen_samples.py`).

M-VAVE and FM-1 are trademarks of their owners; Elektron and Digitakt are trademarks of Elektron Music Machines.
AmperBeats is not affiliated with M-VAVE or Elektron.
