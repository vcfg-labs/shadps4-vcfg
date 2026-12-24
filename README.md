<!--
SPDX-FileCopyrightText: 2026 shadPS4 Emulator Project
SPDX-FileCopyrightText: 2026 VCFG contributors
SPDX-License-Identifier: GPL-2.0-or-later
-->

<h1 align="center">shadPS4 for plugin developers</h1>

<p align="center"><b>Test your GoldHEN plugins on a Linux PC before you risk a crash on a real PS4.</b></p>

<div align="center">

[![Latest release](https://img.shields.io/github/v/release/vcfg-labs/shadps4-vcfg)](https://github.com/vcfg-labs/shadps4-vcfg/releases/latest)
[![License: GPL-2.0-or-later](https://img.shields.io/badge/license-GPL--2.0--or--later-blue)](LICENSE)
[![Based on shadPS4 v.0.21.0](https://img.shields.io/badge/based%20on-shadPS4%20v.0.21.0-6f42c1)](https://github.com/shadps4-emu/shadPS4/releases/tag/v.0.21.0)
[![Discord](https://img.shields.io/badge/Discord-join-5865F2?logo=discord&logoColor=white)](https://discord.gg/bVuF8YxXMT)

[Why](#why-this-exists) ·
[What it caught](#what-it-caught-for-us) ·
[Download](#download-and-run) ·
[For your plugin](#test-your-own-plugin) ·
[Build](#build-from-source) ·
[Limitations](#limitations)

</div>

This is a fork of the [shadPS4](https://github.com/shadps4-emu/shadPS4) emulator that loads GoldHEN plugins (`.prx`) the way a console does: it starts the plugin before the game, lets it hook system functions, and answers GoldHEN SDK calls.
We made it to develop [VCFG](https://github.com/vcfg-labs/vcfg), a frame generation plugin, but nothing in the loader is tied to VCFG.

> [!IMPORTANT]
> This is a developer tool and an unofficial fork. It is not affiliated with or supported by the shadPS4 team.
> If you want to play games, use [upstream shadPS4](https://github.com/shadps4-emu/shadPS4).
> Do not report problems with this fork to upstream.

## Why this exists

On a console, every plugin test is slow: copy the file, start the game, wait, watch it crash, and guess why. If you have no console near you, you cannot test at all.

With this fork, the same test is one command on a PC:

```mermaid
flowchart LR
    A[Build plugin.prx] --> B[run.sh on your PC]
    B --> C{Log is clean?}
    C -- no --> A
    C -- yes --> D[Final test on a PS4]
```

- **A crash costs nothing.** The emulator stops, and the console stays untouched.
- **You see what happened.** One log holds the output of the plugin, the game and the system calls between them.
- **You can compare.** Run the same game with and without the plugin to find out which one is at fault.
- **You can automate it.** Runs need no display, stop on a timer and leave a log that a script can check.

## What it caught for us

These are real cases from VCFG development.

| Case | What the emulator showed |
|---|---|
| **The plugin took memory that the game needed** | In Bloodborne (CUSA03173) the crash was inside the game's own code. The log showed a failed 2.2 GiB allocation just before it. Without the plugin, the same request passed. The plugin was reserving its memory too early. |
| **A path that rarely runs** | When VCFG cannot get its buffers, it must give back the memory it already holds. We forced that failure here and checked that 2.1 MiB came back. Our console tests never reached this path. |
| **Two plugins in one game** | We load two VCFG builds together and check that the second one sees the first and steps aside. We also ran VCFG with another developer's plugin: both installed their hooks without a conflict. That run then stopped on a shader the emulator does not support. |
| **Risky prototypes** | We tried an experimental output upscaler here and learned which output sizes do not fit in memory. |

**It does not catch everything.** One build ran here for 60 seconds without errors and crashed on a console after about 7. The plugin had patched its own pointer and called itself forever. The emulator is the first filter, and the console has the last word.

## Download and run

Get the archive from the [latest release](https://github.com/vcfg-labs/shadps4-vcfg/releases/latest). You need Linux on x86-64, Docker, and at least 4 GB of free RAM.

```sh
tar xf shadps4-vcfg-*-linux-x86_64.tar.gz
cd shadps4-vcfg-*-linux-x86_64
docker build -t vcfg-l2-fork:latest .     # once, downloads the runtime libraries
./run.sh --game /path/to/CUSA00000 --title CUSA00000 --prx /path/to/plugin.prx
```

The game folder must contain `eboot.bin`: a homebrew app, or a game dumped from your own console. It is mounted read-only. There are no games, firmware or keys in this project.

The run stops after 60 seconds. Exit code 124 means that it reached the time limit, which is normal.
Sometimes the emulator hangs while it shuts down and is killed 15 seconds later with exit code 137. If the log shows normal frames until the end, the run is still valid.
Logs are saved to `~/.cache/vcfg-l2-fork/runs/<title>-<time>/<title>/`.

You can also start the `shadps4` file from the archive [without Docker](#without-docker).

## Test your own plugin

1. Run the game without `--prx` first. If it does not work, the problem is not your plugin.
2. Add your plugin with `--prx` and look for these lines in the log:

   ```text
   Loading GoldHEN plugin: 10-plugin.prx
   10-plugin.prx: module_start = 0
   10-plugin.prx: plugin_load = 0x0
   ```

3. Search the log for your own output. `printf` and klog messages both end up there.
4. Seed config files in `<out>/user/data/`, where `<out>` is the folder you pass with `--out`. The plugin sees that folder as `/data`.
5. To test a conflict, repeat `--prx`. Plugins load in the order you give.

**If your plugin has its own hook code:** a system function starts with `movabs r11, imm64; jmp r11` here, not with the usual PS4 prologue. A hook library that checks the first instructions must accept this form.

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

## Build from source

You need Linux on x86-64, Docker, Git, and at least 4 GB of free RAM.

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

Then use `./vcfg-l2/run.sh` in the same way as in [Download and run](#download-and-run).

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

Use the `shadps4` file from the release (it needs glibc 2.38 or newer, for example Ubuntu 24.04, and a Vulkan driver), or build it with the upstream guide for [Linux](documents/building-linux.md).
Put plugins in `custom_modules/<title>/` in the emulator's user folder: `user/` in the current directory if it exists, otherwise `~/.local/share/shadPS4/`. Then set these variables and run `./shadps4 -g /path/to/game/eboot.bin`:

| Variable | Value |
|---|---|
| `SHADPS4_GOLDHEN` | `1` turns GoldHEN support on. |
| `SHADPS4_GOLDHEN_TITLE_ID` | Title ID reported to plugins. Default: the ID of the game. |
| `SHADPS4_PHYSHM_POOL_MB` | Pool size: `4`, `8`, `16`, `24` or `32`. No pool when it is not set. |

## Limitations

- A plugin that works here can still fail on a console. Always do the final test on real hardware.
- Speed in the emulator says nothing about speed on a PS4.
- Hooks do not see calls that one built-in library makes to another inside the emulator.
- Free memory differs from a real console, so check memory limits on hardware.
- Some plugin shaders are not supported yet. The emulator then stops with a message that names the problem.
- GoldHEN syscalls work only on Linux.
- Plugins are native code. They run with the rights of the emulator process, so load only plugins you trust.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). For questions, join the [VCFG Discord](https://discord.gg/bVuF8YxXMT).

## License and credits

[GPL-2.0-or-later](LICENSE), the same as shadPS4. Third-party parts keep their own licenses, listed in [LICENSES](LICENSES) and [REUSE.toml](REUSE.toml).
VCFG itself is a separate project under the MIT license.

**AI-generated code:** the changes in this fork, including the documentation, were written largely with AI tools. The shadPS4 code they are based on is not ours.

Almost all of this code is the work of the [shadPS4 team and contributors](https://github.com/shadps4-emu/shadPS4/graphs/contributors). Please support [their project](https://github.com/shadps4-emu/shadPS4).

"PlayStation" and "PS4" are trademarks of Sony Interactive Entertainment. This project is not affiliated with Sony.
