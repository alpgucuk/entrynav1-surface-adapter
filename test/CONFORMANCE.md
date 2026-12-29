# 800×480 Conformance Contract

This defines a fully reproducible test signal and manifest so two independent surface
adapters (this project's and a partner's, e.g. EntryNavLab) can be compared
pixel-for-pixel without exchanging any proprietary data.

## Frame geometry and colour format

| Field        | Value                                             |
|--------------|---------------------------------------------------|
| Width        | 800 (default; overridable)                        |
| Height       | 480 (default; overridable)                        |
| Pixel format | `RGBA8888`, byte order in memory **R, G, B, A**   |
| Origin       | top-left; rows top → bottom                       |
| Planes       | 1 (packed)                                        |
| Stride       | generator emits `width*4` (= 3200 at 800 px)      |

Stride note: an adapter may internally use a larger row stride (padding). The hash is
defined over the **tightly-packed** `width*4` visible bytes per row only, so adapters
with different padding still agree when the visible pixels match. The manifest records
the stride each adapter actually received, so a stride difference is visible even though
it does not change the hash.

## Test pattern (implementation-independent)

For 0-based frame index `f`, pixel `x ∈ [0,w)`, `y ∈ [0,h)`:

```
R = (x + f) & 0xFF
G = (y + f) & 0xFF
B = (x ^ y) & 0xFF
A = 0xFF
```

No artwork, text or UI — a reproducible gradient/XOR signal only.

## Per-frame hash

FNV-1a style, 64-bit, computed over the packed pixels (`width*4` bytes per row, rows
top→bottom) with these exact unsigned-64 constants:

```
FNV64_OFFSET = 1469598103934665603
FNV64_PRIME  = 1099511628211
h = FNV64_OFFSET
for each byte b (row by row, width*4 bytes per row):
    h = ((h XOR b) * FNV64_PRIME) mod 2^64
```

> Both sides MUST use the identical decimal constants above — the goal is one shared,
> reproducible number. (`FNV64_OFFSET` here is the value hard-coded in
> `examples/cp_hash_plugin.c`; it is not the canonical FNV seed, which is irrelevant as
> long as both implementations use the same constant.) The golden values below were
> produced with exactly these constants; match them and the two implementations agree.

`all_hash` = FNV-1a (same constants) over the concatenation of each per-frame 64-bit hash
written little-endian (8 bytes/frame), in frame order.

## Manifest format

```
# cp_hash_plugin manifest; fnv1a64 over packed RGBA8888 (w*4 per row)
frame=<n> w=<w> h=<h> stride=<stride> format=RGBA8888 fnv1a64=<16 hex>
...
frames=<N> all_hash=<16 hex>
```

## Golden reference — 800×480, 5 frames

Produced by `FRAMES=5 make test` in this package. A partner implementation that follows
this contract MUST reproduce these exactly:

```
frame=0 w=800 h=480 stride=3200 format=RGBA8888 fnv1a64=9bb67d67a4acc383
frame=1 w=800 h=480 stride=3200 format=RGBA8888 fnv1a64=5d475c7080635c83
frame=2 w=800 h=480 stride=3200 format=RGBA8888 fnv1a64=c3a157d5cb03a283
frame=3 w=800 h=480 stride=3200 format=RGBA8888 fnv1a64=694ba6749849bfc3
frame=4 w=800 h=480 stride=3200 format=RGBA8888 fnv1a64=68240cbe0c33ea83
frames=5 all_hash=99770828870d5d34
```

Additional aggregate (independently reproduced by @coldos96 and @salihsavuran):

```
800×480, 30 frames: all_hash=e2c9e79112758e6c
```

### Exit status and frame count

`--frames N` is a **cap** (process at most N). The adapter returns a non-zero exit on a
read error or a **truncated/incomplete final frame** (a stream that ends mid-frame); a
clean EOF at a frame boundary is a normal (zero) exit. Because the cap does not by itself
detect an *under-delivered* stream of complete frames, `run_conformance.sh` additionally
asserts that the manifest recorded exactly `FRAMES` frames.

## How to compare two adapters

1. Both sides build this package (`make`).
2. Both run `FRAMES=<N> make test` (same W/H/FRAMES).
3. Diff the two `build/manifest.txt` files. Identical `all_hash` ⇒ byte-identical pixel
   handling across the shared plugin seam.
4. To test a partner's own adapter `.so`, point the flow at it:
   `CP_ADAPTER_PLUGIN=/path/to/partner.so` — the partner `.so` must either export
   `cp_surface_sink_plugin` directly, or forward frames to `cp_hash_plugin` so the same
   manifest is emitted. The shared contract is the **input signal + manifest**, not any
   one implementation's internals.

## Golden all_hash values (deterministic, host-independent)

| FRAMES | all_hash |
|---|---|
| 5 | `99770828870d5d34` |
| 30 | `e2c9e79112758e6c` |
| 185 | `49b11500139e1cf0` |

The 185-frame depth matches the independent external H.264/Mesa-readback reproduction
(adapter repo #2: 5 golden + 90 constrained-baseline + 90 high-profile H.264 = 185 frames,
71,040,000 pixel comparisons, zero mismatches). In-suite we run the same frame depth through
the real plugin seam, hash-manifest based (no FFmpeg/Mesa dependency).

## Negative control (`test/neg_control.sh`)

`cp_testgen --corrupt-frame N` flips one bit of a single pixel on frame N only. The
dependency-free negative control asserts that corrupting frame 0 — and, separately, the
last frame — each changes the whole-stream `all_hash` (and that the two differ). This proves
the conformance hash is content-sensitive across the entire stream, catching passthrough,
no-op, truncation or frame-drop regressions. `FRAMES=185 ./test/neg_control.sh` → `OK`.
