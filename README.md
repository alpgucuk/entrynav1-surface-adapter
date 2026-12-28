# cp_surface_adapter

A small, self-contained **CarPlay → graphics-surface adapter** extracted from the
EntryNav1-CarPlay research project (milestone M26), packaged for independent build and
collaboration. It takes already-decoded **RGBA8888** video frames and submits them to a
graphics surface through one stable interface (`cp_surface_sink`) with interchangeable
backends:

- **`trace`** — host-runnable dry run. Logs the exact GENIVI/COVESA ILM operation
  sequence and frame cadence it *would* issue. Builds everywhere; needs no ILM/EGL.
- **`ilm`** — the real GENIVI/COVESA IVI LayerManagement (ILM) client + an EGL/GLES2
  native surface. Built only with `-DHAVE_ILM -DHAVE_EGL`; runs where
  `libilmControl`/`libilmClient` + EGL exist (the ARM Linux target), **not** on macOS.
- **`external`** — `dlopen()`s a shared object that implements the same vtable, so a
  partner compositor adapter can plug in **without either side guessing the other's
  internals**. This is the intended integration seam.

Decoding is deliberately **outside** this adapter (modular): upstream you use whatever
decoder you have (NVIDIA OMX on the real unit; VideoToolbox/ffmpeg on a Mac). The adapter
only moves RGBA frames to a surface.

> ## ⚠️ Status — not yet tested on real hardware
> The results in [`test/RESULTS.md`](test/RESULTS.md) are from the **host (macOS) build**
> and the `trace` / `external` backends only. This adapter has **not** been run against a
> real BMW EntryNav1 HMI, and **no test has been performed on a physical vehicle**. The
> real `ilm` backend has not yet been run against a live `LayerManagerService`; the BMW
> HMI `layer_id`/`surface_id` are unknown (supplied by the caller, never guessed); decode
> and MFi/iAP authentication are out of scope here and are neither performed nor bypassed.
> What is proven here is the adapter's **pixel path and plugin seam on the host**, not a
> working CarPlay picture in a car.

> **Design rule:** unknown platform values are never invented. The target `layer_id`
> (and optional `surface_id`) are **caller-supplied inputs** (`--layer-id`/`--surface-id`
> / config). If a backend needs one and it is missing, it refuses with a clear message
> instead of guessing.

## What is in this package

```
include/cp_surface_sink.h            the stable adapter interface (the contract)
src/cp_ilm_adapter_en1.c             CLI driver + source reader (file/FIFO/stdin/tcp)
src/cp_surface_sink_trace.c          trace backend
src/cp_surface_sink_external.c       external (dlopen plugin) backend
src/cp_surface_sink_ilm.c            real GENIVI ILM backend (guest-only)
examples/cp_surface_plugin_example.c minimal external-plugin skeleton
examples/cp_hash_plugin.c            conformance hashing plugin (external backend)
test/cp_testgen.c                    deterministic 800x480 RGBA signal generator
test/run_conformance.sh              end-to-end 800x480 conformance flow
test/CONFORMANCE.md                  the shared 800x480 contract + golden hashes
test/RESULTS.md                      host test results + what is NOT yet tested
Makefile                             portable build (macOS host / ARM Linux guest)
LICENSE                              GNU GPL v3.0 (full text)
LICENSE-COMPLIANCE.md                provenance / third-party / what is NOT included
```

Nothing proprietary is bundled: no BMW software, no HMI artwork, no ILM/GENIVI headers,
no authentication material, no personal data. See `LICENSE-COMPLIANCE.md`.

## Build — macOS (host)

Only `trace` + `external` are built on macOS (there is no `libilm`/EGL here). Requires a C
compiler (Xcode Command Line Tools) and `make`.

```sh
make
```

Produces in `build/`:

- `cp_ilm_adapter` — the adapter (backends: `trace`, `external`)
- `cp_testgen` — the conformance signal generator
- `cp_hash_plugin.dylib` — the conformance hashing plugin
- `cp_surface_plugin_example.dylib` — the example plugin

Quick dry run (no real surface; prints the ILM sequence it would issue):

```sh
printf '' | build/cp_ilm_adapter --backend trace --width 800 --height 480
```

## Build — ARM Linux (the real target / emulated guest)

Needs a C toolchain plus the open GENIVI/COVESA stack and EGL:
`libilmControl`/`libilmClient` (COVESA `wayland-ivi-extension`), `libEGL`, `libGLESv2`,
`libX11`, headers under `ilm/`.

Host (trace + external) build is the same `make`. To add the **real ILM backend**:

```sh
make ilm
```

which compiles with `-DHAVE_ILM -DHAVE_EGL` and links
`-lilmControl -lilmClient -lEGL -lGLESv2 -lX11 -ldl`.

Cross-compiling from another host: pass your cross compiler, e.g.

```sh
make ilm CC=arm-linux-gnueabihf-gcc
```

Running the `ilm` backend needs a live `LayerManagerService` and the **real target
`layer_id`** for the CarPlay layer, supplied explicitly:

```sh
build/cp_ilm_adapter --backend ilm --width 800 --height 480 \
    --layer-id <LAYER_ID> --source <frames.rgba|fifo|tcp:PORT>
```

If `--layer-id` is omitted, the `ilm` backend refuses rather than guessing.

## 800×480 conformance flow

A reproducible, implementation-independent way to compare two adapters pixel-for-pixel.
The generator emits a fully specified 800×480 RGBA signal; the hashing plugin records
frame count, per-frame pixel hash, stride and colour format into a manifest.

```sh
make test                 # default 800x480, 30 frames
FRAMES=5 make test        # match the golden reference in test/CONFORMANCE.md
```

Both collaborators build this package, run the same `W/H/FRAMES`, and diff their
`build/manifest.txt`. Identical `all_hash` ⇒ byte-identical pixel handling across the
shared plugin seam. To drive a partner's own `.so`, set `CP_ADAPTER_PLUGIN=/path/to.so`.
Full spec and golden hashes: `test/CONFORMANCE.md`. Captured host results and the list of
what is **not yet tested on real hardware**: `test/RESULTS.md`.

## Integration (external backend)

A partner compositor adapter exports one C symbol:

```c
const cp_surface_sink_vtbl *cp_surface_sink_plugin(void);
```

returning a vtable whose `open/submit/close` implement the semantics in
`include/cp_surface_sink.h`. `open()` receives the caller's `cp_surface_cfg` (including
any `layer_id`/`surface_id`); the plugin owns how it reaches the real compositor. Drive it
with `--backend external --adapter <plugin.so>`. See `examples/cp_surface_plugin_example.c`
and `examples/cp_hash_plugin.c`.

## License

GNU GPL v3.0-only (`SPDX-License-Identifier: GPL-3.0-only`). Full text in `LICENSE`.
