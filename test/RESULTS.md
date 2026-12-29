# Test results & status

## Scope of what has been tested

> **Important — not yet tested on real hardware.**
> These results are from the **host (macOS) build** and the `trace` / `external` backends
> only. The adapter has **not** been run against a real BMW EntryNav1 HMI, and **no test
> has been done on a physical vehicle**. Specifically, still unverified:
>
> - The real **`ilm` backend** has not been run against a live GENIVI
>   `LayerManagerService` on the ARM target (it builds with `-DHAVE_ILM -DHAVE_EGL`, but
>   an end-to-end run is pending).
> - The BMW HMI **`layer_id` / `surface_id`** for the CarPlay layer are **unknown**; they
>   are caller-supplied inputs and are never guessed. The values shown below (`layer=12`)
>   are placeholders passed on the command line, not real BMW values.
> - **Decode** (NVIDIA OMX on the unit / VideoToolbox-ffmpeg on the Mac) and **MFi/iAP
>   authentication** for a live iPhone session are out of scope for this adapter and are
>   neither performed nor bypassed here.
>
> In short: this proves the adapter's **pixel path and plugin seam** on the host, not a
> working CarPlay picture on a car.

## Host environment

- `Darwin arm64`, Apple clang 17.0.0
- Build: `make` (backends: `trace`, `external`; the `ilm` backend is guest-only)

## 1. 800×480 conformance flow (host)

Command: `FRAMES=5 make test` — `cp_testgen` → `cp_ilm_adapter --backend external` →
`cp_hash_plugin` → manifest.

```
frame=0 w=800 h=480 stride=3200 format=RGBA8888 fnv1a64=9bb67d67a4acc383
frame=1 w=800 h=480 stride=3200 format=RGBA8888 fnv1a64=5d475c7080635c83
frame=2 w=800 h=480 stride=3200 format=RGBA8888 fnv1a64=c3a157d5cb03a283
frame=3 w=800 h=480 stride=3200 format=RGBA8888 fnv1a64=694ba6749849bfc3
frame=4 w=800 h=480 stride=3200 format=RGBA8888 fnv1a64=68240cbe0c33ea83
frames=5 all_hash=99770828870d5d34
```

Re-running the same command reproduces identical hashes (deterministic). These are the
**golden values** in `CONFORMANCE.md`; a partner implementation that follows the contract
must reproduce them byte-for-byte.

## 2. `trace` backend — ILM sequence it *would* issue (host, no real ILM)

Command: `cp_testgen --frames 3 | cp_ilm_adapter --backend trace --layer-id 12 --frames 3`

```
[trace] would issue the following ILM (GENIVI) client sequence:
[trace]   ilm_init()
[trace]   ilm_surfaceCreate(nativehandle=<EGL/X11 window>, w=800, h=480, ILM_PIXELFORMAT_RGBA_8888, &sid)
[trace]   ilm_surfaceSetSourceRectangle(sid, 0, 0, 800, 480)
[trace]   ilm_surfaceSetDestinationRectangle(sid, 0, 0, 800, 480)
[trace]   ilm_layerAddSurface(layer=12, sid)
[trace]   ilm_surfaceSetVisibility(sid, ILM_TRUE)
[trace]   ilm_commitChanges()
[trace] per frame: upload RGBA -> EGL/GLES2 texture, draw, eglSwapBuffers, ilm_commitChanges()
[trace] teardown: ilm_surfaceSetVisibility(sid, ILM_FALSE); ilm_surfaceRemove(sid); ilm_destroy()
[trace] total frames: 3
```

`layer=12` above is a **placeholder** supplied via `--layer-id`, not a real BMW layer id.

## 3. Independent reproductions and fixes (community)

- **@salihsavuran** ran the 5-frame 800×480 flow at `4e4f669` and reproduced
  `all_hash=99770828870d5d34` — byte-for-byte through the `external` plug-in **and** after
  a separate ARM GLES2 software-rendering pass. Chosen integration path: the `external`
  plug-in seam, sources kept separate.
- **@coldos96** independently reproduced both the 5-frame (`99770828870d5d34`) and 30-frame
  (`e2c9e79112758e6c`) aggregates on Linux x86_64 against a Python reference, and filed
  three fixes (issues #1–#3), now applied:
  - **#1** strict-C11 build (`_POSIX_C_SOURCE` in `cp_surface_sink_trace.c`) + truncated-
    frame exit status + runner frame-count assertion.
  - **#2** GLES2 upload now honours padded row stride (per-row upload / repack).
  - **#3** the `ilm` backend fails closed: setup errors unwind partial init, geometry is
    validated, and submit/swap/commit errors propagate.

### M30 regression (host, macOS arm64, Apple clang 17)

- Plain `make` (no `CSTD` override) builds clean, no warnings.
- 5-frame aggregate `99770828870d5d34` and 30-frame `e2c9e79112758e6c` — match the goldens.
- Runner frame-count assertion catches under-delivery (fed 3 frames, expected 5 ⇒ FAIL).
- Exit-status cases: truncated frame ⇒ 1; unbounded partial frame ⇒ 1; exact stream ⇒ 0;
  unbounded clean EOF ⇒ 0; short capped stream ⇒ 0 (runner catches the shortfall);
  zero-frame ⇒ 0.
- `ilm` backend (#2/#3): compiles clean with `-Werror` against the ILM/EGL/GLES2/X11
  signatures. Its runtime failure-injection lifecycle test (host-only mocks) has **not**
  been run in this environment; that, and any real-compositor/ARM run, remain for the
  partners' Linux setups.

## What a partner can verify now

- Build the package on macOS and ARM Linux.
- Reproduce the 800×480 golden manifest (`all_hash=99770828870d5d34`).
- Plug an own adapter `.so` into the `external` seam and diff manifests.

## What still needs real hardware / emulation to verify

- Running the `ilm` backend against a live `LayerManagerService` on the ARM guest.
- Supplying the real BMW `layer_id`/`surface_id` and confirming the CarPlay surface
  actually composites on the EntryNav1 HMI.
- Any on-vehicle behaviour (decode via NVIDIA OMX, MFi/iAP, iDrive input).

## M34 (2026-12-29) — Dec 29 community reproductions + in-suite coverage

- **coldos96, adapter repo #4** (external-plugin fail-closed): a plugin whose `open()`
  refuses (returns non-zero) left the external wrapper's `ext_state` and its `dlopen`
  reference live (only the outer sink was freed). Fix applied to
  `src/cp_surface_sink_external.c`: on a non-zero plugin `open()`, `dlclose` the handle,
  free the wrapper state and clear `s->state`; the refusing plugin still unwinds its own
  partial state (we do not call its `close()`). coldos96 verified with `dlopen(..,RTLD_NOLOAD)`
  loader-state checks, 50× refuse/success cycles, ASan/UBSan, strict C11 `-Werror`.
  Our regression after the fix: 5/30/185 goldens all match; negative control passes.
- **coldos96, adapter repo #2** (independent external readback, 2026-12-28/29): published
  adapter joined to a real host EGL/GLES2 pbuffer + software H.264 decoder (FFmpeg/libx264,
  Mesa llvmpipe, Linux x86_64). 5 golden + 90 constrained-baseline H.264 (L3.1, no B-frames)
  + 90 High-profile H.264 (B-frames) = **185 frames, 71,040,000 pixel comparisons, zero
  mismatches** (`glReadPixels` vs software-decoded RGBA). Deliberately inverted-Y shader →
  384,000 mismatches, adapter exits 1. Host-only: no ILM, NVIDIA OMX, ARM guest, vehicle,
  iPhone or real CarPlay. Recorded here as an **independent external** reproduction; the
  FFmpeg/Mesa harness is NOT bundled (heavy host deps).
- **In-suite adaptation (dependency-free):** added the 185-frame golden `49b11500139e1cf0`
  and `test/neg_control.sh` (one-bit frame corruption → whole-stream hash must diverge),
  mirroring coldos96's frame-depth + negative-control discipline through our hash-manifest
  seam with no FFmpeg/Mesa requirement.
- **Evidence tier:** all of the above is SYNTHETIC/host-only. No real BMW HMI, ILM
  compositor, NVIDIA decoder, ARM guest or physical vehicle was exercised.
