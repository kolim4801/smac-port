# Khadas VIM1S bring-up (minimum target)

Deploy, run and smoke-test smacport on the **Khadas VIM1S** — Amlogic S905Y4
(4× Cortex-A35 ~2 GHz), 2 GB-class RAM, Mali-G31 MP2 via Panfrost/GLES, KMSDRM-capable.
This is the minimum hardware bar (MASTER-PLAN §7); budgets are proxy-measured from L2,
device-confirmed at the L4 gate, regression gates (`perf-check`) afterwards.
Family sibling of `swat3-port`/`isleforge`/`realmrun` — same board, same precedents
(`docs/VIM1S.md` there).

## 1. Board state (measured 2026-11-17)

The live board runs the **vim1s-console Buildroot 2025.02** image (kernel 7.0.0,
glibc userland): no native toolchain, no cmake, no cgroup filesystem. Two usable
SDL2 stacks on the device:

| Stack | Location | Drivers |
|---|---|---|
| Buildroot SDL2 2.30.0 | `/usr/lib/aarch64-linux-gnu/` | (runtime only, no headers) |
| Debian userland SDL2 2.30.0 | `/mnt/programs/usr/lib/aarch64-linux-gnu/` | kmsdrm/opengles2/wayland + Debian Mesa EGL/GLES2 |

Access from the build host: `ssh vim1s` / `board-ssh` / `board-cp push|pull`
(`DEVICE-SSH-ACCESS.md` in the organizer). HDMI: `card1-HDMI-A-1` connected
(`card0` has no connector → `SDL_KMSDRM_DEVICE_INDEX=1`).

So everything is **cross-built on the build host** and only run on the board.

## 2. Build path A — static musl (required smoke path)

Proven isleforge/swat3 bring-up path (no loader dance, runs anywhere): musl.cc cross GCC
(`/srv/storage/tmp/ifbench/aarch64-linux-musl-cross/`) + minimal **static SDL2 2.30.11**
(dummy video/audio, software renderer — no X11/Wayland/KMSDRM/GL) from
`/srv/storage/tmp/ifbench/sysroot-musl/`. Project overlay in `/srv/storage/tmp/smac-vim1s/`
(`musl-toolchain.cmake`, `pc-musl/sdl2.pc` with absolute -L/-I into the ifbench sysroot;
toolchain sets `aarch64-linux-musl-gcc`, `CMAKE_EXE_LINKER_FLAGS=-static`):

```sh
cmake -S . -B /srv/storage/tmp/smac-vim1s/build-musl -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=/srv/storage/tmp/smac-vim1s/musl-toolchain.cmake \
  -DCMAKE_BUILD_TYPE=Release
cmake --build /srv/storage/tmp/smac-vim1s/build-musl
```

Result: **1 646 176 B** static-pie, stripped (≤ 12 MB §7 budget). Under dummy video
the `--render auto` path logs `no opengles2 render driver` and falls back to the
software rasterizer by design (L0-3).

**Full-board-class QEMU smoke (4 cores)** uses cross-arch ctest with qemu-user
binfmt registered on the build host (functional/determinism smoke only; emulator
overhead makes wall-clock `perf` gates native-only per `MASTER-PLAN.md §7`).

```sh
SDL_VIDEODRIVER=dummy systemd-run --scope --quiet \
  -p MemoryMax=1600M -p CPUQuota=400% \
  ctest --test-dir /srv/storage/tmp/smac-vim1s/build-musl -E "^(render|perf)" --output-on-failure --no-tests=error
```

`-E "^(render|perf)"`: `render*` requires the host offscreen+EGL stack absent
from static dummy SDL2, and `perf*` wall-clock frame/startup limits run on native
hardware — **9/9 passed** (L0-6, 2026-11-17), incl. `replay`/`replay_e2e`.

**Strict MASTER-PLAN.md §7 proxy acceptance (2 cores)** runs on a **native ARM64
proxy** (not `qemu-user`), including `-L perf -V`:

```sh
SDL_VIDEODRIVER=dummy systemd-run --scope --quiet \
  -p MemoryMax=512M -p CPUQuota=200% -p AllowedCPUs=0-1 -p MemorySwapMax=0 \
  ctest --test-dir /srv/storage/tmp/smac-vim1s/build-musl -E "^(render|perf)" --output-on-failure --no-tests=error && \
SDL_VIDEODRIVER=dummy systemd-run --scope --quiet \
  -p MemoryMax=512M -p CPUQuota=200% -p AllowedCPUs=0-1 -p MemorySwapMax=0 \
  ctest --test-dir /srv/storage/tmp/smac-vim1s/build-musl -L perf -V --no-tests=error
```

## 3. Build path B — board SDL2 .so (KMSDRM/HDMI path)

realmrun/swat3-proven method: link dynamically against the board's own Debian SDL2
(mini sysroot pulled to the host: `/srv/storage/tmp/vim1s-sdl2-sysroot/`, overlay
`sdl-toolchain.cmake` + `pc-sdl/` in `/srv/storage/tmp/smac-vim1s/`), exe links
`-Wl,--allow-shlib-undefined` (SDL2's deps exist only on the board). Runs go through
the **Debian loader** so libc/EGL/Mesa stay self-consistent:

```sh
L=/mnt/programs/lib/aarch64-linux-gnu/ld-linux-aarch64.so.1
P=/mnt/programs/usr/lib/aarch64-linux-gnu:/mnt/programs/lib/aarch64-linux-gnu:/usr/lib
SDL_VIDEODRIVER=kmsdrm SDL_KMSDRM_DEVICE_INDEX=1 \
  $L --library-path $P ./smacport-sdl --render gles2 --ticks 60
```

Result: 68 256 B stripped; `backend gles2 @ 1024x768, test pattern` on the real
HDMI scanout, `ticks=60`, rc=0 (L0-6, 2026-11-17). "Could not restore CRTC" on
teardown is the known benign SDL KMSDRM shutdown message.

## 4. L0-6 board smoke results (2026-11-17)

Binaries staged in `/root/smac-vim1s/` on the board (`smacport` static musl,
`smacport-sdl` board-SDL2).

| Check | Command | Result |
|---|---|---|
| Fixed-tick loop | `SDL_VIDEODRIVER=dummy ./smacport --ticks 60` | rc=0, soft fallback under dummy |
| Determinism (L0-5) | `./smacport --replay 300` (×2) | `replay=300 digest=bd2acc471cbbc983 ok` both runs — MATCH, digest identical to the qemu/cgroup reference (cross-arch, endianness-stable hash) |
| KMSDRM/HDMI test pattern | path B, `--render gles2 --ticks 60` | gles2 @ 1024x768 presented on `card1-HDMI-A-1`, rc=0 |

Per §7, budgets are measured on the cgroup-limited ARM64 proxy from L2, confirmed on
this board at the L4 gate, and become regression gates (`perf-check`) afterwards
(family precedent).
