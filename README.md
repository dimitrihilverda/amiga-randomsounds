# RandomSounds

A small AmigaOS tool that picks a random sound file from a folder and plays it after a
random delay. It plays every file in the folder once before starting the round again (a
"shuffle bag", so you never get the same sound twice in a row and nothing gets starved).
It runs completely hidden — no window, no Shell, nothing on screen — and on Kickstart 2.0
and up it can be stopped with a global hotkey.

## Is there something that already does this?

Not that I know of, at least not all four things at once (random file + random interval +
no repeats until the folder is exhausted + hidden + global hotkey). The usual DIY route on
Aminet is a DOS/ARexx loop around a player such as `Play16`, but that leaves you with a
visible process and no way to stop it with a key. On 2.0+ a commodity is the proper
AmigaOS mechanism for a background tool with a global hotkey, so that's what this is.

## One binary, three tiers

The same executable loads and runs from Kickstart 1.3 upwards. It checks what the machine
actually has at run time and never calls anything that isn't there.

| | Kickstart 1.3 (V34) | Kickstart 2.0 (V37) | Kickstart 3.0 (V39) |
|---|---|---|---|
| Random playback, shuffle bag | yes | yes | yes |
| IFF 8SVX | yes | yes | yes |
| Tooltypes and CLI options | yes | yes | yes |
| Global hotkeys and Exchange | — | yes | yes |
| WAV/AIFF/… via `datatypes.library` | — | — | yes |
| `PATTERN` syntax | `#?`, `*`, `?` | full AmigaDOS | full AmigaDOS |
| How to stop it | `Break` | hotkey, Exchange, `Break` | same |

The first line it writes to the log tells you which tier it picked, e.g.
`started, exec V40, dos V40, commodities yes, datatypes yes`.

## What's in here

| File | |
|---|---|
| `RandomSounds` | The compiled executable (m68k, ~13 KB, Kickstart 1.3 and up). |
| `RandomSounds.adf` | Ready-to-use disk: program, icon with tooltypes, `Sounds` drawer with three demo samples, and the source. |
| `RandomSounds.lha` | The same contents as an archive. |
| `RandomSounds.c` | The source. |
| `RandomSounds.rexx` | No-compiler ARexx fallback (no hotkey). |
| `build.sh`, `tools/` | Build the executable and reassemble the ADF/LHA. |

## How far this has been tested

It compiles clean (no warnings) with vbcc against the NDK 3.2 headers, and every file in
the ADF and the LHA has been read back out and hash compared. It has also been **run under
WinUAE on all three tiers**, booted from floppy with the sound folder on a directory hard
drive:

| Kickstart | Workbench | Reported | Result |
|---|---|---|---|
| 1.3 (34.20) | 1.3 | `exec V34, dos V34, commodities no, datatypes no` | played all samples via the built-in 8SVX loader |
| 2.05 (37.299) | 2.1 | `exec V37, dos V37, commodities yes, datatypes no` | same, plus the commodity |
| 3.1 (40.63) | 3.0 | `exec V40, dos V40, commodities yes, datatypes yes` | played `via datatypes` |

On every tier: `io_Error` 0 on every write, `2 channel(s)` (a left+right pair, so samples
come out centred), and period 321 — which is 3546895 / 11025 Hz, so the PAL clock
detection picked the right branch.

Also verified:

- **The quit hotkey works.** `Ctrl+Alt+S` was sent to the running emulator and the log
  ended with `stopped`.
- **Shuffling works.** Six consecutive rounds ran `Blip Ping Chirp`, `Blip Ping Chirp`,
  `Ping Blip Chirp`, `Ping Blip Chirp`, `Blip Chirp Ping`, `Chirp …`, and never repeated a
  file across a round boundary.
- **`Run >NIL: <NIL:` really detaches** — the startup-sequence carried on.
- **A second launch leaves the first alone.** The running copy logged
  `a second copy was launched; carrying on` and kept playing for another nine rounds,
  while the new copy logged `already running; leaving that copy alone and exiting`.
- **The datatypes fallback is graceful.** When `datatypes.library` was present but could
  not classify the file, it logged the reason and quietly played it with the built-in 8SVX
  loader instead.

Still untested: the `NEXTKEY` hotkey, WAV specifically (`wav.datatype` was never part of
OS 3.x — it is a separate install, so only the datatypes *path* could be verified, using
`8svx.datatype`), and real hardware.

**Known wart:** if two copies write to the same `LOG` file at the same moment, a line can
come out mangled — both append to the same file and the two writes can land on the same
offset. Diagnostics only; playback is unaffected.

## Installing

**From the ADF** — write it to a Gotek/floppy and open the disk on Workbench. You can
double-click `RandomSounds` straight from the disk to try it; the shipped icon has
`PLAYATSTART=YES`, so you get a sound immediately and then one every 60–300 seconds. It
also has `LOG=RAM:RandomSounds.log` switched on, so if nothing happens you can read why.
Put either tooltype in brackets — `(PLAYATSTART=NO)` — to turn it off.

To install it, drag `RandomSounds` and the `Sounds` drawer wherever you want them. The
icon already carries every tooltype, including `DONOTWAIT`, so dropping it straight into
`SYS:WBStartup` works as-is.

Note the delay is the whole point of the program: with the defaults it is quiet for one to
five minutes between sounds. If you start it *without* `PLAYATSTART` and hear nothing, it
is almost certainly waiting rather than broken — turn `LOG` on to confirm.

**Shell / user-startup** — add this to `S:User-Startup`:

```bash
Run >NIL: <NIL: SYS:Tools/RandomSounds SOUNDDIR=SYS:Tools/Sounds MINDELAY=60 MAXDELAY=300
```

The `>NIL: <NIL:` is what makes it silent and detaches it from the Shell window. On 1.3
this is the way to start it, since there are no tooltype-carrying WBStartup drawers and no
hotkey — note the CLI number that `Run` prints (or find it with `Status`) so you can
`Break <n> C` later.

Put your own samples in the `Sounds` drawer; the three demo files (`Ping`, `Blip`,
`Chirp`) are only there so the disk makes a noise out of the box.

## Options

Given as icon tooltypes, or as `NAME=VALUE` arguments on the command line.

| Option | Default | Meaning |
|---|---|---|
| `SOUNDDIR` | `PROGDIR:Sounds` (`Sounds` on 1.3) | Folder to play from. `PROGDIR:` only exists from 2.0 on. |
| `MINDELAY` | `60` | Shortest gap between sounds, in seconds. |
| `MAXDELAY` | `300` | Longest gap between sounds, in seconds. |
| `PATTERN` | `#?` | Filename filter. Full AmigaDOS patterns on 2.0+; on 1.3 only `#?`, `*` and `?`. |
| `VOLUME` | `64` | 0–64. |
| `QUITKEY` | `ctrl alt s` | Global hotkey that stops the program (2.0+). |
| `NEXTKEY` | `ctrl alt n` | Global hotkey that plays the next sound immediately (2.0+). |
| `PLAYATSTART` | `NO` | `YES` plays one sound straight away instead of waiting first. |
| `PRECEDENCE` | `0` | audio.device allocation precedence. Lower it (e.g. `-50`) if you don't want it stealing channels from a music player. |
| `CX_PRIORITY` | `0` | Commodity broker priority (2.0+). |
| `LOG` | *(off)* | Path to a log file, e.g. `RAM:rs.log`. Very useful while setting up — it records the detected tier, every scan, every file played, which loader was used, and any error. |

Hotkey syntax is the standard commodities one: `ctrl alt s`, `rcommand help`,
`shift alt f1`, and so on.

## Notes

- The folder is re-scanned at the start of every round, so you can drop new sounds in (or
  remove some) while it's running and they'll be picked up next time round.
- Channels are only held while a sound is actually playing, so the rest of the time other
  programs have all four. If none are free the sound is skipped rather than stolen.
- Whole samples are loaded into Chip RAM, so very large files on a stock A500 may fail;
  they're skipped and logged rather than crashing.
- Compressed (Fibonacci-delta) 8SVX is skipped — resave those uncompressed.
- Starting a second copy while one is already running is harmless: the new one notices,
  says so in the log and exits, and the running copy carries on playing.
- The hotkeys are swallowed, so they won't type stray characters into whatever window has
  focus.

## Rebuilding

```bash
bash build.sh
```

Needs vbcc with the **m68k-kick13** target, the **NDK** headers merged into
`$VBCC/targets/m68k-kick13/include` (built against NDK 3.2), plus Python 3 with Pillow and
amitools. The compile itself is:

```bash
vc +kick13 -O2 RandomSounds.c -o RandomSounds -lamiga
```

The kick13 target is deliberate, and not because the code is 1.3-only: it assembles
kick1-compatible hunks and links **without `-Rshort`**. The normal `aos68k` target emits
`HUNK_RELOC32SHORT`, which Kickstart 1.3 cannot LoadSeg — so that build would refuse to
start on a 1.3 machine no matter what the code did. Everything above V34 is reached only
after a run-time version check.

Two consequences for the source, both deliberate:

- vbcc's kick13 `amiga.lib` has no `ArgArrayInit()`, so tooltypes are read directly with
  `GetDiskObject()`/`FindToolType()` and CLI arguments with a small `NAME=VALUE` parser.
- `AllocVec`, `CreateMsgPort`, `CreateIORequest`, `AllocDosObject`, `AddPart`, `FPuts` and
  `VFPrintf` are all V36+, so there are small hand-rolled equivalents near the top of the
  file. `BeginIO()` is the one amiga.lib call that remains.

Add `-DNO_DATATYPES` for a build without the datatypes path.

`build.sh` also regenerates the icons (`tools/amigaicon.py`), the demo samples
(`tools/mk8svx.py`) and the ADF/LHA (`tools/build_release.py`, `tools/lhawrite.py` — a
small `-lh0-` writer, because 7-Zip can read LZH but not write it).

## RandomSounds.rexx — the no-compiler version

`RandomSounds.rexx` does the same shuffle-bag/random-delay job in ARexx. It has **no
hotkey** — you stop it with `Break`. It also needs an external player command. Edit the
settings at the top of the script, then:

```bash
Run >NIL: <NIL: rx SYS:Tools/RandomSounds.rexx
```

Stop it by finding its process number with `Status` and doing `Break <n>`.
