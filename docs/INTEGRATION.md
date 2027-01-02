# Integration guide — plugging `cp_surface_adapter` into a real HMI setup

Audience: collaborators running a real EntryNav1 `HmiMain3D` environment (e.g. @cemck's
QEMU setup) or an ARM GLES2 renderer (e.g. @salihsavuran's EntryNavLab). This describes
how to build our adapter and connect it across the `external` plug-in seam — **no BMW
files are exchanged; inputs stay local to each contributor.**

## 1. Build

```sh
make            # macOS host: trace + external backends, generator, plugins
make ilm        # ARM Linux guest: adds the real GENIVI ILM backend
                #   (-DHAVE_ILM -DHAVE_EGL; links ilmControl/ilmClient/EGL/GLESv2/X11)
make test       # 800x480 conformance flow (golden all_hash in test/CONFORMANCE.md)
```

Strict `-std=c11` on Linux builds clean now (no `_POSIX_C_SOURCE` override needed).

## 2. Conformance handshake first (no BMW files)

Before any real surface, confirm we agree pixel-for-pixel:

```sh
FRAMES=5  make test     # expect all_hash=99770828870d5d34
FRAMES=30 make test     # expect all_hash=e2c9e79112758e6c
```

Both already reproduced by @salihsavuran (incl. an ARM GLES2 software pass) and @coldos96
(Linux x86_64, Python reference). Diff your `build/manifest.txt` against these.

## 3. Two ways to connect

### A. Our adapter as the surface sink (we feed your compositor)

Build the real backend and run it against your live `LayerManagerService`, supplying
**your** BMW layer id (we never guess it):

```sh
make ilm
build/cp_ilm_adapter --backend ilm --width 800 --height 480 \
    --layer-id <YOUR_LAYER_ID> [--surface-id <ID>] [--dst x,y,w,h] \
    --source <frames.rgba | fifo | tcp:PORT>
```

Pixel contract the `ilm`/GLES2 path expects (matches @salihsavuran's test sink):
RGBA8888, top-left origin, `submit(rgba, w, h, stride)`, `stride >= w*4`. Padded strides
are handled (per-row upload / repack); tightly packed `stride == w*4` is the fast path.
The backend fails closed: if `ilm_init`, EGL/GLES setup, surface creation or any
rect/layer/visibility/commit step fails, it unwinds and returns an error rather than
reporting a half-built surface.

### B. Your compositor as the sink (you receive our frames)

Export one C symbol from your `.so`:

```c
const cp_surface_sink_vtbl *cp_surface_sink_plugin(void);
```

whose `open/submit/close` match `include/cp_surface_sink.h`. Then:

```sh
build/cp_ilm_adapter --backend external --adapter <your_plugin.so> \
    --width 800 --height 480 --layer-id <YOUR_LAYER_ID> --source <...>
```

`open()` receives the full `cp_surface_cfg` (your `layer_id`/`surface_id` included); your
plug-in owns how it reaches the compositor. See `examples/cp_surface_plugin_example.c`
and `examples/cp_hash_plugin.c`.

## 4. First real-surface joint test (proposed)

Matching @cemck's suggestion: get the original 800×480 main menu on screen and confirm one
controller input moves the highlight Multimedia→Radio, with our adapter as the surface
sink (path A) **in your environment** using your local inputs.

- **QEMU machine:** digetx `tegra2_qemu` (commit `dee0a08`), board `tegra2-qemu`, 2×
  Cortex-A9, 1 GiB.
- **Framebuffer:** RGBA8888 → XRGB8888 → guest `/dev/fb0` (your `/display.so` row-flip +
  RGBA→XRGB path); our adapter emits RGBA8888 `stride=w*4`.

We contribute the adapter/harness; you run the BMW-file side locally and we compare
hashes/results.

## 5. Boundaries

GPL-3.0-only, our own code. No BMW binaries/artwork/PSdZData/firmware is bundled or
exchanged. No authentication (MFi/iAP) is performed or bypassed. No vehicle writes. The
real `layer_id`/`surface_id` are always supplied by you, never guessed.

## 6. Descriptor-aware input (M49 v0.2) + IDEmu hands-on

The sink ABI (`include/cp_surface_sink.h`) is unchanged — RGBA8888, top-left, stride. M49
v0.2 adds a **separately versioned front-end**, `include/cp_surface_normalize.h` /
`src/cp_surface_normalize.c` (`cp_surface_submit_described()`), which validates a described
input and normalizes it to an owned top-left **opaque** RGBA buffer *before* the unchanged
sink is called. See [`docs/FORMAT_SPEC.md`](FORMAT_SPEC.md) for the full contract and the six
@coldos96 review points it implements.

- **BGRX → RGBA** synthesizes `A=255`; the pad byte `X` is never copied into alpha.
- **Non-opaque RGBA** input is rejected (first opaque-frame contract).
- Bounds are checked (stride ≥ 4·w, readable length ≥ (h−1)·stride + 4·w, no overflow,
  no retained pointers). Unknown order/origin/geometry is refused.

The driver exposes it via two optional flags (default behaviour unchanged):
```sh
./build/cp_ilm_adapter --backend ilm \
    --width <w> --height <h> \
    --in-format bgrx --in-origin bottom \      # or rgba / top, as your sink reports
    --layer-id <REAL_LAYER_ID_FROM_YOUR_GUEST> \
    --frames 1 --source one_asymmetric_frame.raw
```

### Two distinct emulator targets (do not conflate)
- **IDEmu (`libilm_stub.c`, @SirNumb):** separate HMI/app RGBA outputs + a host visibility
  switch; does **not** run the original LayerManager service, currently ignores the requested
  pixel format, and returns success even if its control-device write is not delivered. → good
  for an **isolated display/restore** test, **not** vendor-ILM compatibility proof.
- **@cemck's guest:** a separate milestone — please record exact masks, pitch, origin and sink
  type from the running guest (a row flip alone does not establish origin).

### Priority lifecycle to demonstrate
Original iDrive/HMI menu visible → our surface visible with one still frame → close → original
menu visible again (HMI → app → HMI), then read back and hash only the canonical visible pixels.
Record: run ID, dimensions, input format/origin, backend, and shim-vs-service. No real-unit
performance claim is made or expected. No BMW files exchanged; no MFi/auth/security bypass; no
vehicle writes. Real `--layer-id`/`--surface-id` are always supplied by you, never guessed.
