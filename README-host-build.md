# Host build guide

This document describes the current supported host-side build workflow for murm386/FRANK firmware.

## Supported CPU targets

CMake accepts the following CPU targets:

```text
CPU_TARGET=286
CPU_TARGET=386
CPU_TARGET=386_XRIP
```

Both Windows (`build.bat`, `build_all.bat`) and Unix (`build.sh`, `build_all.sh`) wrappers support all three targets. `CPU_TARGET=386` selects the i386/486/586 core. `CPU_TARGET=386_XRIP` selects the pico-286 interpreter from `572890a`, with the guest CPU fixed to 386.

## Toolchain

The project CMake file is set up for Pico SDK 2.2.0 and the RP2350 ARM toolchain used by the Pico VS Code extension:

- Pico SDK: **2.2.0**
- ARM GCC toolchain: **14_2_Rel1**
- picotool: **2.2.0**
- CMake: **3.13 or newer**

Other compatible Pico SDK/toolchain installations may work, but these are the versions encoded in the current tree.

### Linux / macOS / WSL

Either use a Pico SDK installation discoverable by the project, or export `PICO_SDK_PATH` before configuring:

```sh
export PICO_SDK_PATH=/path/to/pico-sdk
```

Ninja must be available. The build scripts explicitly configure CMake with `-G Ninja` so the same generator/layout is used on every host.

### Windows

The easiest supported setup is the Raspberry Pi Pico VS Code extension. The project automatically includes:

```text
%USERPROFILE%/.pico-sdk/cmake/pico-vscode.cmake
```

when that file exists.

`build.bat` requires `cmake`, `ninja`, and the ARM toolchain to be available in the environment. Running it from a Pico SDK-enabled terminal or the VS Code integrated terminal is recommended. If an existing build directory was created by Visual Studio/MSBuild, the script detects the generator mismatch and recreates that build directory automatically.

## Single-variant build

Linux/macOS/WSL:

```sh
./build.sh [options]
```

Windows:

```bat
build.bat [options]
```

Defaults:

| Setting | Default |
|---|---|
| CPU target | `286` (both wrappers; selectable) |
| Board | `M1` |
| Audio | `I2S` |
| RP2350 clock | `504` MHz |
| PSRAM max clock | `66` MHz |
| Build type | `Release` |
| Build directory | `build` |
| Clean configure | Windows: enabled (`CLEAN=1`); Unix: disabled (`CLEAN=0`) |

### Main options

| Option | Values / meaning |
|---|---|
| `--cpu` | `286`, `386` or `386_XRIP` (both wrappers) |
| `-b`, `--board` | `M1`, `M2`, `PC`, `Z2`, `C2` |
| `-c`, `--clock` | RP2350 clock in MHz |
| `-p`, `--psram` | maximum QSPI PSRAM clock in MHz |
| `--vga` | force VGA output |
| `--hdmi` | force HDMI output |
| `--debug` | `DEBUG_ENABLED=ON` |
| `--diag` | `DIAG_ENABLED=ON` |
| `--emm` | `EMM=ON` |
| `--no-paging` | disable guest-RAM paging |
| `--build-type` | CMake build type, default `Release` |
| `--build-dir` | alternate CMake build directory |
| `-j`, `--jobs` | explicit parallel-job count |
| `--clean` | delete the selected build directory first |

Short forms are also accepted:

```text
-286 -386 -386_XRIP
-M1 -M2 -PC -Z2 -C2
-252 -378 -504
```

Examples:

```sh
./build.sh -M1 -504 -p 66 --clean
./build.sh -M1 -504 -p 66
./build.sh -M2 --hdmi
./build.sh -Z2 --no-paging
```

Windows uses the same options:

```bat
build.bat -M1 -504 -p 66 --clean
```

### Runtime audio selection

Audio is no longer a build-script dimension. M1, M2 and Z2 firmware contain both PWM and I2S backends and select between them at runtime; Win+F11 stores an optional boot override in `/.config/286/force_pwm` or `/.config/286/force_i2s`, while the absence of both markers enables autodetect. PC hardware is PWM-only; C2 is I2S-only. Consequently `--audio`, `-i2s`, `-pwm` and `AUDIO_TYPE` are no longer build options.


## Building all supported variants

Linux/macOS/WSL:

```sh
./build_all.sh all
```

Windows:

```bat
build_all.bat all
```

On both hosts the CPU argument is optional and defaults to `all` (all three targets). Pass `286`, `386` or `386_XRIP` to build only that CPU target, e.g. `./build_all.sh 386`.

Additional options are forwarded to every `build.sh` / `build.bat` invocation. `--emm` is intentionally rejected here because `build_all` controls EMM itself and builds both states. Use the first positional argument instead of `--cpu` in `build_all.sh`. For example:

```sh
./build_all.sh 386 -504 -p 66 --clean
```

The production matrix now has two firmware classes for each board/EMM combination:

1. the paging firmware;
2. `--no-paging` — separate direct-QSPI guest-RAM firmware (`-np`).

In both, Win+F11 selects the video adapter: `Hercules`, `MCGA 64K`, `EGA 128K`, `EGA 256K`, `VGA 128K`, `VGA 256K` or, with guest RAM in QSPI PSRAM, `VGA 512K`. The selected profile is stored as `video=` in `./config/386/config.ini` and takes effect after restart.

With five boards and two EMM states this gives 20 builds per CPU target. Both release-matrix wrappers build **40 variants** for `all`. Audio does not multiply the build matrix because it is selected at runtime.

Each variant gets a separate directory below:

```text
build/all/<board>-<cpu>/
build/all/<board>-<cpu>-emm/
```

This prevents stale CMake cache values from one variant leaking into another.

## Firmware output

CMake writes firmware to:

```text
bin/<build-type>/
```

For example:

```text
bin/Release/m1p2-386-504MHz-1.6V-P66-v1.18-np.uf2
```

The output name is generated by CMake from board, CPU target, clock, PSRAM limit, audio type and firmware version.

## Video/RAM implications

The active adapter is selected at runtime with Win+F11 and persisted in `[murm-286]` as `video=HERCULES`, `TGA`, `MCGA`, `EGA128`, `EGA256`, `VGA128`, `VGA256` or `VGA512`. In the paging firmware it also decides where the page cache is:

| Runtime profile | VRAM | Paging cache placement |
|---|---:|---|
| `HERCULES` | 64 KiB | `gfx_buffer + 136K`, 120 KiB / 60 pages |
| `TGA` | 128 KiB | `gfx_buffer + 136K`, 120 KiB / 60 pages |
| `MCGA` | 64 KiB | `gfx_buffer + 64K`, 192 KiB / 96 pages |
| `EGA128` | 128 KiB | `gfx_buffer + 128K`, 128 KiB / 64 pages |
| `EGA256` | 256 KiB | `RAM_4_EXT`, 40 KiB / 20 pages |
| `VGA128` | 128 KiB | `gfx_buffer + 128K`, 128 KiB / 64 pages |
| `VGA256` | 256 KiB | `RAM_4_EXT`, 40 KiB / 20 pages |

`HERCULES` takes 128 KiB of SRAM: its 64 KiB are planes 0 and 1, and the character generator is in plane 2. `TGA` has its eight pages of 16 KiB there, one after the other. The 8 KiB behind them hold the code that only the selected one of these two profiles runs (`HERCULES_CODE` and `TGA_CODE` in `src/video_profile.h`, sections `.hercules_code` and `.tga_code`, the latter with the 8×8 font): both are linked for that address, stay in flash and are copied when the profile is selected, so the other profiles and the heap do not pay for them.

`EGA256` uses the same 256 KiB physical SRAM layout as `VGA256`, but exposes EGA BIOS/INT 10h/BDA capabilities rather than VGA/VBE capabilities. `VGA512` is `VGA256` plus 262 KiB of PSRAM for VBE 101h and is not available while paging is active.

The profile must be loaded from `config.ini` before the paging layout is configured. The paging implementation lives in `src/ega128_paging.c`; SD-backed paging uses `tmp/pagefile.sys`, and supported boards can use their PSRAM paging backend when available.

`NO_PAGING=ON` selects the separate direct-QSPI guest-RAM memory model. The wrapper scripts expose this as `--no-paging`; CMake appends `-np` to the firmware basename. Normal builds explicitly use `NO_PAGING=OFF`.

## CMake without wrapper scripts

The equivalent direct configure command is:

```sh
cmake -S . -B build \
  -DCMAKE_BUILD_TYPE=Release \
  -DCPU_TARGET=286 \
  -DBOARD=M1 \
  -DCPU_SPEED=504 \
  -DPSRAM_SPEED=66 \
  -DNO_PAGING=OFF
cmake --build build --parallel
```

On Windows the same `-D` options are used; only shell quoting differs.

## Important CMake options not exposed by the normal scripts

`NO_PAGING` still defaults to `ON` at the raw CMake level, but the normal wrapper scripts pass `NO_PAGING=OFF`. Use `--no-paging` only for the separate direct-QSPI build.

### Native EZ applications without QSPI PSRAM

The `NO_PAGING=OFF` firmware can execute EZ XIP images with paged guest RAM.
Build with `XLAT=OFF` for a board without QSPI PSRAM.
The loader programs the image's code and read-only data into spare Flash after
the firmware and places writable data, BSS and the ARM stack in SRAM. A normal
exit releases the Flash reservation. Identical sectors are reused on the next
load, and resident programs keep their allocations.

Build the host converter and the example `TESTXIP.EXE` with the Pico SDK
configured for app builds.

```sh
cmake -S apps/elf2ez -B build-elf2ez -DELF2EZ_HOST=ON
cmake --build build-elf2ez --config Release
cmake -S apps/test -B build-test-xip -DNATIVE_DOS_EZ_XIP=ON
cmake --build build-test-xip --config Release
```

The example is written to `apps/compiled/fdos/test/TESTXIP.EXE`.

For other apps, enable `NATIVE_DOS_EZ_XIP`, build the relocatable ARM ELF and
pass it to the rebuilt `elf2ez --xip -o APP.EXE`. Use `dos_phys_*` for pageable
DOS structures. `dos_alloc_low()` provides stable shared DOS buffers when the
page cache has room. Writable image data, the ARM stack and native `malloc()`
still need to fit in the available SRAM.

The project also contains developer/profiling switches such as `PROFILE_ENABLED`, `SUBSYS_PROFILE`, `PIN_CLOCKS`, `CODE_PROFILE`, `PC_SAMPLE`, `BB_PROFILE`, `FAST_FETCH`, `DISK_CACHE`, `AUTOTYPE` and `CONTROL_STACK`.

They are intentionally not part of the normal build-script interface. Use direct CMake options for development experiments so production build scripts stay deterministic.

## SD data directory

The data directory is tied to `CPU_TARGET` by CMake. The 286 build uses `286/` and `.config/286/`. Both 386 builds use `386/` and `.config/386/`. The `tmp/` directory is used for `pagefile.sys` when SD-backed paging is active.

## Clean/reconfigure behaviour

`build.sh` / `build.bat` rerun CMake configure with the normal wrapper options. In the current Windows `build.bat`, `CLEAN=1` is the default, so the selected build directory is removed before every build; `--clean` therefore does not change the default Windows behaviour.

`build_all` additionally uses one build directory per board/EMM/paging variant. This is intentional: several project options are CMake cache entries and must not accidentally carry state from another build.

## Release script

`release.sh` is a separate legacy release-packaging workflow and is not used by `build_all.sh` / `build_all.bat`. When release policy is updated, it should be reviewed independently against the current 286/386 release matrices rather than assumed to match these scripts automatically.
