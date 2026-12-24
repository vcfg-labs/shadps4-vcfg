<!--
SPDX-FileCopyrightText: 2026 shadPS4 Emulator Project
SPDX-FileCopyrightText: 2026 VCFG contributors
SPDX-License-Identifier: GPL-2.0-or-later
-->

# shadPS4 for VCFG

A fork of the [shadPS4](https://github.com/shadps4-emu/shadPS4) emulator that can load GoldHEN plugins.
We use it to test [VCFG](https://github.com/vcfg-labs/vcfg), a frame generation plugin for PS4 games, on a Linux PC before we test on a console.

> [!IMPORTANT]
> This is a developer tool and an unofficial fork. It is not affiliated with or supported by the shadPS4 team.
> If you want to play games, use [upstream shadPS4](https://github.com/shadps4-emu/shadPS4).
> Do not report problems with this fork to upstream.

Based on shadPS4 **v.0.21.0**. To see every change, run `git log v.0.21.0..HEAD` or `git diff v.0.21.0`.

## What is different from upstream

**GoldHEN plugins** (only when `SHADPS4_GOLDHEN=1`)

- Loads the files in `custom_modules/<title>/` in name order and calls `plugin_load` in each one.
- Answers the GoldHEN SDK syscall (500): version, klog, process info, and read and write of process memory. Loading or unloading a PRX through the SDK is not supported.
- Shows built-in libraries such as `libkernel` and `libSceVideoOut` in the module list, so plugins can find and hook their functions.
- Can create a named physical memory pool (syscalls 629 and 630), which VCFG uses.

**Shader recompiler** (always on)

- More instructions: `V_DIV_SCALE`, `V_DIV_FMAS`, `V_DIV_FIXUP`, `V_SAD_*`, 96-bit and 128-bit `DS_READ` and `DS_WRITE`, `S_OR_SAVEEXEC` and `S_ANDN2_SAVEEXEC`.
- Any `V_CMP_CLASS` mask, and shaders without an `OrbShdr` footer.
- Buffer loads where the descriptor is selected per lane.

**System libraries** (always on)

- More `libSceLibcInternal` functions, including the `printf` and `scanf` families.
- Fixes for `snprintf` buffer overflows and for functions with many variadic arguments.
- Module info reports segment protection as CPU protection bits instead of raw ELF flags.

**Test scripts**: [`vcfg-l2/`](vcfg-l2) builds and runs the emulator in Docker, with no display needed.

## Requirements

- Linux on x86-64. The GoldHEN syscalls work only on Linux.
- Docker and Git.
- At least 4 GB of free RAM.
- A game dumped from your own console, or a homebrew ELF. This repository contains no games, firmware or keys.

## Quick start

```sh
git clone https://github.com/vcfg-labs/shadps4-vcfg.git
cd shadps4-vcfg
git submodule update --init --recursive --depth 1
./vcfg-l2/build.sh
```

The first build is slow. By default it uses 2 CPUs and 4 GB of RAM. To give it more:

```sh
L2_JOBS=5 DOCKER_LIMITS="--cpus=5 --memory=8g --memory-swap=8g" ./vcfg-l2/build.sh
```

Run a game with a plugin for 60 seconds:

```sh
./vcfg-l2/run.sh --game /path/to/CUSA00000 --title CUSA00000 --prx /path/to/plugin.prx
```

The game folder must contain `eboot.bin`. It is mounted read-only.
Logs are saved to `~/.cache/vcfg-l2-fork/runs/<title>-<time>/<title>/`.
Exit code 124 means that the run reached its time limit, which is normal.

## Options of `run.sh`

| Option | What it does |
|---|---|
| `--game <dir>` | Folder with `eboot.bin`. |
| `--elf <file>` | Runs one ELF file instead of a game folder. |
| `--title CUSAxxxxx` | Title ID. Required. |
| `--prx <file>` | Plugin to load. Repeat it for more plugins; they load in the given order. |
| `--seconds N` | Time limit. Default: 60. |
| `--out <dir>` | Output folder. |
| `--image <tag>` | Docker image to run. Default: `vcfg-l2-fork:latest`. |
| `--gpu` | Uses the host GPU. AMD with Mesa RADV only. The default is software rendering, which is slow. |
| `--window` | Shows the emulator on your X display. |
| `--netpool [MB]` | Creates the physical memory pool: 4, 8, 16, 24 or 32 MB. Default: 32. |
| `--no-goldhen` | Turns GoldHEN support off. |

Both scripts also read `VCFG_L2_CACHE` (default `~/.cache/vcfg-l2-fork`) and `DOCKER_LIMITS`.

## Without Docker

Build as described in the upstream guide for [Linux](documents/building-linux.md).
Put plugins in `custom_modules/<title>/` in the emulator's user folder, then set these variables:

| Variable | Value |
|---|---|
| `SHADPS4_GOLDHEN` | `1` turns GoldHEN support on. |
| `SHADPS4_GOLDHEN_TITLE_ID` | Title ID reported to plugins. Default: the ID of the game. |
| `SHADPS4_PHYSHM_POOL_MB` | Pool size: `4`, `8`, `16`, `24` or `32`. No pool when it is not set. |

## Limitations

- A plugin that works here can still fail on a console. Always do the final test on real hardware.
- Speed in the emulator says nothing about speed on a PS4.
- Plugins are native code. They run with the rights of the emulator process, so load only plugins you trust.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). For questions, join the [VCFG Discord](https://discord.gg/ARjeXpZAk).

## License and credits

[GPL-2.0-or-later](LICENSE), the same as shadPS4. Third-party parts keep their own licenses, listed in [LICENSES](LICENSES) and [REUSE.toml](REUSE.toml).
VCFG itself is a separate project under the MIT license.

Almost all of this code is the work of the [shadPS4 team and contributors](https://github.com/shadps4-emu/shadPS4/graphs/contributors). Please support [their project](https://github.com/shadps4-emu/shadPS4).

"PlayStation" and "PS4" are trademarks of Sony Interactive Entertainment. This project is not affiliated with Sony.
