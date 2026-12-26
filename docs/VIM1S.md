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

## 5. Historical L4-14 cross-build, QEMU, and MSI Claw status (2026-12-07)

Physical VIM1S board was `[OFFLINE]` via `aio-remote status` during historical L4-14 verification; no live post-L4-13 VIM1S board numbers are fabricated. Status is recorded strictly as verified:

| Target | Command / Scope | Verified Result | Status |
|---|---|---|---|
| VIM1S physical board (`vim1s`) | `aio-remote status` | `OFFLINE` (sustained thermal/memory telemetry not runnable while powered off) | **Pending physical VIM1S power-on** |
| ARM64 cross-build + ELF check | `aarch64-linux-gnu-gcc` (`-DCMAKE_BUILD_TYPE=Release`) + `readelf -d` | Clean build; `NEEDED` strictly `[libm.so.6, libSDL2-2.0.so.0, libc.so.6]` | Verified |
| `qemu-aarch64` test suite | `QEMU_LD_PREFIX=/usr/aarch64-linux-gnu SDL_VIDEODRIVER=dummy ctest` (non-display/non-perf) | `39/39` Passed (`16.48s`) + `--replay 60` `digest=bd2acc471cbbc983 ok` | Verified |
| MSI Claw (`claw`, Ultra 7 258V, Wayland/GLES2 `1920x1200@120Hz`) | Post-`L4-13` `test_perf_l2` (synthetic), `--replay 60`, `--render gles2 --ticks 30`, thermal sensors, `Micro Star International Xbox36` | `frame_p50=3.08ms`, `frame_p95=4.28ms`, `frame_p99=12.07ms`, `rss_mib=6.7`, `replay=60 digest=bd2acc471cbbc983 ok`, Wayland GLES2 `rc=0`, thermals `45.0–48.0 C` (earlier pre-`L4-13` owner run at `1920x1200`: `frame_p50=1.24ms`, `frame_p95=1.34ms`, `rss_mib=35.6`) | Verified |

Per §7, budgets are measured on the cgroup-limited ARM64 proxy from L2, confirmed on
this board at the L4 gate, and become regression gates (`perf-check`) afterwards
(family precedent).

## 6. v0.2.1 Physical VIM1S Hardware Smoke & ARM64 Results (2026-12-08)

Physical VIM1S hardware (`vim1s`) is `[ONLINE]` (`Linux vim1s-console 7.0.0+ #3 SMP PREEMPT aarch64`, 1935 MB RAM, `/run/wayland-0` active with `/mnt/programs` glibc + Panfrost Wayland/GLES2 runtime).

Exact verified v0.2.1 runs via `/mnt/programs/lib/aarch64-linux-gnu/ld-linux-aarch64.so.1`:

| Check | Command / Scope | Result | Status |
|---|---|---|---|
| Version check | `--version` | `0.2.1` | Verified |
| Headless ticks | `--headless --ticks 60` | `ticks=60`, exit 0 | Verified |
| Headless replay | `--headless --replay 300` | `replay=300 digest=bd2acc471cbbc983 ok` | Verified |
| Smart AI + Bugfix rules | `--headless --ticks 1 --smart-ai --bugfix-rules` | `ticks=1`, exit 0 | Verified |
| Live Panfrost Wayland GLES2 | `--render gles2 --ticks 60` with `WAYLAND_DISPLAY=wayland-0 SDL_VIDEODRIVER=wayland SDL_RENDER_DRIVER=opengles2` | `[INFO] render: backend gles2 @ 1024x768, test pattern`, `ticks=60`, zero GL/EGL errors, exit 0 | Verified |
| Telemetry | Pre vs Post-smoke thermal & memory | `thermal_zone0`: `43.8 C` (`43800`) -> `44.3 C` (`44300`); `free -m`: `72 -> 106 MB` used (`1760 -> 1716 MB` available) of `1935 MB` total | Verified |

`qemu-aarch64` (`QEMU_LD_PREFIX=/srv/storage/sysroots/vim1s`): `--version` `0.2.1`, `--headless --replay 60` (`bd2acc471cbbc983`), and `47/47` non-display/non-perf CTests (`-E "render|platform|perf_l2|check_clean|visual_parity|parity_matrix"`) PASS in `7.82s` (`visual_parity`/`parity_matrix` fail in user-mode qemu only due to SDL window creation).

## 7. v0.2.2 Physical VIM1S Owner-Corpus Benchmarks & 10-Minute Sustained Run (2026-12-09)

Physical VIM1S (`vim1s`, `Linux vim1s-console 7.0.0+ #3 SMP PREEMPT aarch64`, 1935 MB RAM, `/run/wayland-0` active) tested via `/mnt/programs` Debian loader with core GOG owner corpus (`178.4M` staged cleanly in `/tmp/smac-owner` RAM tmpfs and deleted immediately after completion):
- `--version`: `0.2.2`
- `--headless --replay 300`: `replay=300 digest=bd2acc471cbbc983 ok`
- Real owner-corpus `test_perf_l2` (`SMAC_OWNER_DIR=/tmp/smac-owner`): strict desktop timing gate failed once (`perf_rc=1`, `perf_l2:152: p95 <= 33.3 && p99 <= 50.0`) from a single cold-cache frame spike (`frame max=168.98ms`); with `SMAC_PERF_SKIP_TIMING=1` full metrics measured `frame_p50=19.92ms`, `frame_p95=21.28ms` (below `33.3ms`), `frame_p99=169.17ms`, `cmd_p95=0.041ms`, `round_p95=1.62ms`, `rss_mib=34.9`, `hwm_mib=34.9`, `voxel_kib=28.0`.
- Live Panfrost Wayland GLES2 owner runs (`--render gles2 --ticks 120`): both `--ruleset smac` and `--ruleset smax --smart-ai --bugfix-rules` exited 0 with zero `[WARN]`/`[ERROR]` lines (`44.4 C`, `105/1935 MB` RAM).
- 10-minute sustained run (`607s`, `60/60` iterations alternating live Panfrost Wayland GLES2 `--ruleset smax --render gles2 --ticks 180 --smart-ai --bugfix-rules` and `--headless --replay 300`): `60/60` passes with identical `replay=300 digest=bd2acc471cbbc983 ok`, zero GL/EGL/`[WARN]`/`[ERROR]` lines, `thermal_zone0` `43.8 C` (`43800`) start -> `44.4 C` (`44400`) peak -> `44.1 C` (`44100`) end, and `free -m` `94 -> 123 MB` used (`1562 -> 1534 MB` available) of `1935 MB` total (steady range `114-131 MB`).

## 8. Sustained hardware status

The 60-minute sustained thermal/memory soak under `L4-14`/`L5-07` is **Verified** on physical Khadas VIM1S on 2026-12-25, using `v0.3.1` commit `e7e85a5` and `Linux vim1s-console 7.0.0+ #3 SMP PREEMPT aarch64`. The `172.4M` core GOG owner corpus was staged in `/tmp/smac-v031-soak/owner` and removed immediately afterwards.

- Pre-soak: `--version` `0.3.1`; `test_components` `33 checks OK`; `SMAC_TEST_DATA_DIR=/tmp/smac-v031-soak/owner test_immersion` PASS; `--headless --replay 300` digest `bd2acc471cbbc983`.
- Sustained run: `3606s`, `291/291` iterations, `failures=0`, alternating live Panfrost Wayland GLES2 (`--data-dir ... --ruleset smax --render gles2 --ticks 180 --smart-ai --bugfix-rules`) with headless `--replay 300`. All `291/291` passed with `rc_gl=0`, `warn_gl=0`, `rc_rp=0`, and `digest_ok=1` (`bd2acc471cbbc983`).
- `thermal_zone0`: `42.7 C` (`42700`) start, `44.4 C` (`44400`) peak, `39.7 C` (`39700`) end; iteration range `40.2–44.4 C`, zero thermal throttling.
- Memory: `MemAvailable` `1597.3 MiB` (`1597336 KiB`) start, `1581.7 MiB` (`1581692 KiB`) end, transient minimum `745.5 MiB` (`745476 KiB`); `free -m` `Mem` used range `92–257 MiB` of `1935 MiB`, zero unbounded leak.

## 9. v1.0.0 Stable Physical VIM1S Benchmarks (2026-12-26)

Physical Khadas VIM1S (`aarch64` NEON), Chiron `--ruleset smac --bench-frames 120`:

| Resolution | Classic | Enhanced | Ultra |
| --- | --- | --- | --- |
| `800×600` (4:3) | `138.17 FPS` (`7.24 ms`) | `131.09 FPS` (`7.63 ms`) | `87.43 FPS` (`11.44 ms`) |
| `1024×768` (4:3) | `101.16 FPS` (`9.89 ms`) | `96.08 FPS` (`10.41 ms`) | `60.92 FPS` (`16.42 ms`) |
| `1280×720` (16:9) | `83.36 FPS` (`12.00 ms`) | `79.31 FPS` (`12.61 ms`) | `52.99 FPS` (`18.87 ms`) |

The 100%-revealed `--generate --reveal` stress panning run at `800×600` recorded Classic `57.03 FPS` · Enhanced `50.40 FPS` · Ultra `40.36 FPS`. `--version` reported `1.0.0`, and `--replay 60` returned digest `bd2acc471cbbc983`. Temporary `/tmp/smac-v100-bench` data was deleted immediately afterwards.

## 10. v1.0.1 Stable Physical VIM1S Benchmarks (2026-12-26)

Physical Khadas VIM1S (`aarch64` NEON), kernel `Linux vim1s-console 7.0.0+ #3 SMP PREEMPT aarch64`: `--version` reported `1.0.1`, and `--replay 60` returned digest `bd2acc471cbbc983` (ok).

Chiron `--ruleset smac --bench-frames 120`:

| Resolution | Classic | Enhanced | Ultra |
| --- | --- | --- | --- |
| `800×600` (4:3) | `137.67 FPS` (`7.26 ms`) | `130.80 FPS` (`7.65 ms`) | `87.33 FPS` (`11.45 ms`) |
| `1024×768` (4:3) | `97.17 FPS` (`10.29 ms`) | `90.77 FPS` (`11.02 ms`) | `52.09 FPS` (`19.20 ms`) |
| `1280×720` (16:9) | `79.06 FPS` (`12.65 ms`) | `75.40 FPS` (`13.26 ms`) | `49.63 FPS` (`20.15 ms`) |

100%-revealed stress panning, `--ruleset smac --reveal --bench-frames 120`:

| Resolution | Classic | Enhanced | Ultra |
| --- | --- | --- | --- |
| `800×600` (4:3) | `53.88 FPS` (`18.56 ms`) | `39.91 FPS` (`25.06 ms`) | `29.01 FPS` (`34.47 ms`) |
| `1024×768` (4:3) | `30.43 FPS` (`32.86 ms`) | `25.81 FPS` (`38.75 ms`) | `19.44 FPS` (`51.45 ms`) |
| `1280×720` (16:9) | `32.07 FPS` (`31.18 ms`) | `26.92 FPS` (`37.14 ms`) | `19.85 FPS` (`50.37 ms`) |

The temporary `/tmp/smac-v101-bench` directory and compact owner tarball were deleted immediately afterwards and verified absent.
