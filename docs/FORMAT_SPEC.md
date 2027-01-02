# M49 — Shared Image Format Specification (EntryNav1 surface interchange)

**Status: v0.2 (M53) — @coldos96's technical review applied (EntryNav-Research#4, 2027-01-02). The
six review points are folded in below (§ "v0.2 changes"). The existing `cp_surface_sink` ABI is
unchanged; v0.2 is delivered as a separately versioned front-end.**

This document pins down the one concrete divergence between the collaborating seams — a **pixel
format mismatch**, not a logic mismatch — so that a decoded CarPlay frame can be handed to the
**real BMW graphics environment** and land correctly. The synthetic sinks exist only to de-risk
that real attempt; they are not the goal.

---

## 0. Priority and scope

- **Primary objective:** the first correct single-frame image transfer into the **real EntryNav1
  GENIVI graphics environment** (LayerManager/ILM client surface). Everything in this spec is in
  service of that, not of producing more synthetic runs.
- **Synthetic conformance is a minimal gate, not a deliverable.** We define the *smallest* check
  that proves two sinks agree on format before anyone attempts the real surface. We deliberately do
  **not** propose a broad synthetic matrix.
- **Nothing proprietary.** No BMW binaries, firmware, SWFLs, keys, vehicle data or personal data on
  our side. Host-only, GPL-3.0-only.
- **Real-hardware values are read, never guessed.** No real/vendor surface IDs, no coding values, no
  Apple HID/format constants are invented in this spec. Fields that can only be known from a real
  unit are marked **[UNVERIFIED — REAL HW]** and left as "must be read from the target."

---

## 1. The real target surface (the thing we are actually aiming at)

On EntryNav1 the UI is a GENIVI **LayerManager/ILM** composition. The CIC first-hand report
(@frvnzz, wdijahah/bmw-cic-mmi#387) is that the layer-show path is the LayerManager client export
`lmgrShowDisplayables`, and that **video is a separate hardware plane** (3× 1280×480 YCbCr 4:2:2 /
UYVY the DSP writes into), distinct from the UI layer. On EntryNav the managed video path is
`CExternalPlayerController` (our own RE), again separate from the UI LayerManager surface.

Consequence for a software-decoded CarPlay frame: it would have to enter through a **LayerManager
client surface** (the UI seam / our adapter), converted to that surface's native pixel layout — not
through the managed YCbCr video plane. Whether a client surface can carry CarPlay video at real-time
on real EntryNav is **[UNVERIFIED — REAL HW]**.

**What must be read from the real surface before first transfer (do not guess):**

| Property | How obtained | Status |
| --- | --- | --- |
| Surface ID(s) | from the real ILM/LayerManager config on the target | **[UNVERIFIED — REAL HW]** — never invented (community-reported `0xAA01` is **not** adopted here) |
| Native pixel format (RGBA vs BGRX vs other) | from the surface's declared format | **[UNVERIFIED — REAL HW]** |
| Row stride / pitch | from the surface descriptor | **[UNVERIFIED — REAL HW]** |
| Origin / row order | from the surface descriptor | **[UNVERIFIED — REAL HW]** |
| Whether alpha is honoured by the compositor | from the real compositor behaviour | **[UNVERIFIED — REAL HW]** |

This spec defines a **format descriptor** (below) so that, once these are read from the real surface,
both seams can target them without conflating conventions.

---

## 2. Pixel formats

Exact byte order in memory, increasing address, per 32-bit pixel.

### 2.1 `RGBA8888` (our external surface-adapter interface — VERIFIED in our code)

| byte offset | 0 | 1 | 2 | 3 |
| --- | --- | --- | --- | --- |
| channel | R | G | B | A |

- Alpha is a **meaningful** channel on this interface.
- This is our adapter's declared input format (`cp_surface_sink_external`), verified against our own
  source and goldens — **not** asserted about any real BMW surface.

### 2.2 `XRGB8888` little-endian (coldos96 emulated sink — coldos96 first-hand, EMULATOR)

| byte offset | 0 | 1 | 2 | 3 |
| --- | --- | --- | --- | --- |
| channel | B | G | R | X (pad) |

- The 4th byte is **padding (X)**, not alpha; its value carries no compositing meaning.
- This is coldos96's **emulated** direct sink (QEMU host), not a real BMW surface.

### 2.3 The two MUST NOT be conflated

They differ in **both** (a) channel order (RGBA vs BGRX) **and** (b) whether byte 3 is alpha or pad.
A frame passed between the seams must be converted through the descriptor in §3, never
reinterpreted in place.

---

## 3. Format descriptor (the contract object)

Every frame handed across a seam carries an explicit descriptor. No field is inferred.

| Field | Meaning | Allowed values (this spec) |
| --- | --- | --- |
| `channel_order` | byte[0..3] → channel mapping | `RGBA` \| `BGRX` (extensible; the real surface's value is **[UNVERIFIED — REAL HW]**) |
| `alpha_semantics` | is byte 3 alpha or pad? | `alpha_meaningful` \| `pad_ignored` |
| `pad_value` | value written into a pad byte when `pad_ignored` | `0x00` \| `0xFF` (stated, not assumed) |
| `width`, `height` | visible pixels | e.g. 800×480, 1280×480 |
| `stride_bytes` | **bytes per row**, stated separately from `width*4` | ≥ `width*4`; padded strides are explicit. Reuses the resolution of adapter issue #2 (padded RGBA stride), not re-derived |
| `origin` | first row in memory | `top_left` \| `bottom_left` (GL textures are commonly `bottom_left`) |
| `colorimetry` | YUV→RGB convention of the producer | `BT601_limited` \| `BT601_full` (see §3.1) |

### 3.1 Colorimetry

- CarPlay/AirPlay H.264 is conventionally **BT.601, limited (video) range**; the producer and the
  consumer's YUV→RGB step (scalar oracle and/or GLES2 shader) must declare the **same** value before
  any per-pixel diff is meaningful. coldos96's scalar BT.601 2×2 path is a suitable reference oracle.
- The exact range/matrix of a **real** captured CarPlay frame on EntryNav is **[UNVERIFIED — REAL HW]**
  and must be confirmed against a real frame before it is treated as settled.

---

## 4. LayerManager surface lifecycle

A frame is delivered over a named surface with an explicit lifecycle. No real surface IDs assumed.

1. **init** — the ILM/LayerManager client must be initialised (`ilm_init` equivalent) before any
   surface is addressed. A sink that is asked to operate without init **must refuse** (matches
   coldos96's V14: the ILM plugin refused to load without `ilm_init`, assigned no surface IDs).
2. **open(surface)** — a **test** surface for conformance, or, on the real target, the surface ID
   **read from the real config** (§1). `open` carries the §3 descriptor.
3. **submit(frame)** — one framebuffer whose layout exactly matches the descriptor. The producer
   does **not** retain decoder-owned plane pointers beyond the call (coldos96's "no retained decoder
   pointers" rule).
4. **close(surface)** — release wrapper-owned resources. A release/reopen cycle must be supported
   (coldos96 V12 reopened at frame 480 from a keyframe; V14 passed release/reopen).

Real-surface binding (step 2 on hardware), real surface visibility switching against the stock HMI
(returning the layer when the reversing camera / HMI needs it, per frvnzz), and real compositor
timing are **[UNVERIFIED — REAL HW]**.

---

## 5. Error handling (fail-closed)

Consistent with adapter issues #1–#5 (already landed):

- **Init missing → refuse** (no surface touched), per §4.1.
- **Descriptor mismatch** (e.g. `channel_order` or `stride_bytes` not as declared) → reject the
  frame; do **not** silently reinterpret bytes. This is the whole point of §2.3.
- **Failed `open()`** → the wrapper releases its own resources (`dlclose` the handle, free wrapper
  state, clear state) and does **not** call the plugin's `close()` after a failed `open()`; the
  refusing plugin unwinds its own partial state. (Landed at `1b9b997`.)
- **Stride/width inconsistency** (`stride_bytes < width*4`) → reject (padded-stride contract, issue #2).
- **Stale result** → a conformance pass requires a fresh per-run result; a stale manifest must not
  pass (issue #5 / PR #6).

## 6. Minimal compatibility gate (NOT a synthetic matrix)

The smallest check that proves format agreement before a real-surface attempt. Intentionally small.

- **One descriptor round-trip:** a frame produced as `BGRX/pad_ignored` and consumed as
  `RGBA/alpha_meaningful` (and the reverse) converts through §3 and matches a scalar oracle, with the
  pad byte handled per `pad_value` (matched or masked, as declared).
- **One stride case:** a padded `stride_bytes > width*4` frame is read correctly (issue #2 parity).
- **One origin case:** a `bottom_left` frame is not delivered flipped against a `top_left` consumer.
- **One negative control:** a single-bit frame corruption must diverge the whole-stream hash
  (existing `--corrupt-frame` control), so the gate can actually fail.

That is the gate. We do **not** add further synthetic resolutions, FPS sweeps or B-picture matrices
here; those do not move us toward real-hardware transfer and are out of scope for this spec.

---

## 7. Integration conditions for the collaborating components

### 7.1 coldos96's component (emulator sink + decoder + oracle)

- **Declares** `channel_order=BGRX`, `alpha_semantics=pad_ignored`, and its `pad_value`, `stride_bytes`,
  `origin`, `colorimetry` per §3. (Today: XRGB8888 little-endian, BT.601 scalar.)
- **Provides** the scalar BT.601 2×2 path as the reference **oracle** for §3.1.
- **Refuses** to operate without ILM init (§4.1), assigns no guessed surface IDs.
- **Licensing:** harness/patch license review completed before either side bundles the other's
  fixtures. No fixtures exchanged until then.
- **Status:** emulator/host-only; establishes format + correctness, **not** real-hardware behaviour
  or real-time performance. **[UNVERIFIED — REAL HW]**

### 7.2 cemck's component (QEMU `display.so` sink, real `HmiMain3D` guest)

- **Known first-hand (from the coordination thread):** cemck runs the **stock `HmiMain3D`** with
  working menu navigation on a patched tegra2-qemu guest (firmware 130.016.001), and cemck's
  `/display.so` does a **RGBA→XRGB conversion plus a row-flip** into the guest `/dev/fb0`. So its
  declared values start as `channel_order=BGRX`, `alpha_semantics=pad_ignored`, and an `origin` that
  differs from ours by the row-flip — which is exactly why §3's `origin` field is in the contract.
- **Still to declare precisely (§3):** the actual per-channel masks, `stride_bytes`, row order and
  colorimetry **as read from the real guest sink** — not assumed. These are the values needed before
  the first on-screen frame.
- Must honour §4 lifecycle and §5 fail-closed behaviour.
- **Status:** QEMU guest running the **real** `HmiMain3D`/LayerManager — the closest thing to the
  real BMW graphics environment short of physical hardware; still **[UNVERIFIED — REAL HW]** for a
  physical unit and for real-time behaviour.

### 7.3 Our component (surface-adapter + ILM backend + hash-manifest seam)

- **Declares** `channel_order=RGBA`, `alpha_semantics=alpha_meaningful` (§2.1).
- **Provides** the license-cleared (GPL-3.0-only, host-only) test sink + scalar reference oracle that
  read §3, so seams can be diffed frame-for-frame, and the §5 fail-closed paths (issues #1–#5).
- **Does not** provide real surface IDs, firmware or any BMW asset.

---

## 8. Verified vs. unverified (quick reference)

| Claim | Basis | Verified on real BMW HW? |
| --- | --- | --- |
| Our adapter interface is RGBA8888 (alpha meaningful) | our source + goldens | our interface, yes; **real surface: NO** |
| coldos96 sink is XRGB8888 BGRX (pad) | coldos96 first-hand | emulator only — **NO** |
| UI enters via LayerManager client surface; video is a separate YCbCr plane | @frvnzz (CIC), our RE | CIC first-hand; **EntryNav real: NO** |
| iPhone sends High Profile + CABAC, honours size/maxFPS, no profile-negotiation field | @frvnzz (CIC) | CIC logs; **EntryNav real: NO** |
| iPhone requests an MFi auth certificate, then projection stalls | @mathisverleye02 (MINI 19F7-004.003.003) | first-hand on a 19F7 sibling; **our unit: NO** |
| Real surface ID / format / stride / origin / alpha handling | — | **NONE — must be read from target** |
| Real-time performance of software decode + transfer | — | **NONE — emulator ≠ hardware** |
| `libnvomx.so` HW decode path / Tegra2 HP+CABAC HW support | community forward-looking claim | **NO** |

---

## 9. Open questions before a real first transfer

1. Read the real LayerManager/ILM surface descriptor (ID, format, stride, origin, alpha) from the
   target — the §3 fields currently marked **[UNVERIFIED — REAL HW]**.
2. Confirm a real captured CarPlay frame's colorimetry (§3.1) rather than assuming BT.601-limited.
3. Confirm whether a client surface can carry CarPlay video at all on real EntryNav (vs the managed
   `CExternalPlayerController` YCbCr plane).
4. The MFi authentication certificate (Mathis's stop point; our `CAuthDevice`/libBMWiAP onboard
   coprocessor) is a **separate** blocker upstream of image transfer and out of scope for this spec.
5. The SoC identity (T20 vs T30) still governs whether any hardware-assisted decode is possible; it
   remains unresolved for our 19F7.

---

*On @coldos96's approval this becomes the versioned format reference both runs cite.*

---

## v0.2 changes (M53) — @coldos96 review applied

Each point below amends the sections above; the existing `cp_surface_sink` vtable/ABI
(`include/cp_surface_sink.h`) is **unchanged**. v0.2 is implemented as a separately
versioned front-end: `include/cp_surface_normalize.h + src/cp_surface_normalize.c`
(`cp_surface_submit_described()`).

1. **ABI stays stable (amends §2.1, §4).** The current sink accepts only RGBA8888 / top-left /
   stride and carries no buffer length. For the first milestone we **normalize into an owned,
   top-left, opaque RGBA buffer before** calling the unchanged `cp_surface_sink_submit()`. Any
   descriptor-aware ABI is a *new, separately versioned entry point* — the vtable layout is never
   changed. Implemented: `cp_surface_submit_described()`.

2. **Alpha is unambiguous (amends §2.2, §2.3, §3 `alpha_semantics`/`pad_value`).**
   BGRX→RGBA **synthesizes A=255 and never copies X into A**. RGBA→BGRX loses alpha, so the first
   opaque-frame contract **rejects non-opaque RGBA input** (`CP_NORM_ENONOPAQUE`); straight vs
   premultiplied alpha is deferred to a later explicitly versioned revision if non-opaque is ever
   supported. `pad_value` is **output storage only**. Conformance compares **canonical visible
   pixels**, never input pad bytes or row padding.

3. **Bounds are validated at the conversion boundary (amends §3 `stride_bytes`, §5).**
   width/height > 0; checked size_t arithmetic; `stride_bytes ≥ 4*width`; readable input length
   `≥ (height−1)*stride + 4*width`; destination capacity computed without overflow; **no retained
   decoder pointers** (everything is copied); unknown order/origin/geometry rejected; source and
   destination are never silently aliased. The input buffer length is an explicit parameter
   (`buf_len`), since the sink signature alone cannot establish it.

4. **Colorimetry: matrix vs range kept separate (amends §3.1).** BT.601-**limited** is a *synthetic
   test choice*, not a confirmed property of all CarPlay streams. Record the source metadata or mark
   it explicitly unknown. The **first interchange milestone is RGB→RGB only** — no YUV conversion is
   repeated at this boundary (YUV matrix/range stay with the decoder, not this seam).

5. **Two distinct emulator targets (amends §1, §7.2).**
   - **IDEmu (SirNumb):** uses a guest `libilm_stub.c` with **separate HMI/app RGBA outputs and a
     host visibility switch**; it does **not** run the original LayerManager service, it currently
     **ignores the requested pixel format**, and it **returns success even if its control-device
     write cannot be delivered**. → good for an **isolated display/restore** test, **not** proof of
     vendor-ILM compatibility.
   - **cemck's guest:** a **separate milestone**. Record exact **masks, pitch, origin and sink type
     from the running guest** — a row flip alone does **not** establish either side's origin.

6. **Lifecycle & evidence (amends §6, §4).** Local **test** IDs only. One **asymmetric still
   frame** → independent **readback/hash of canonical visible pixels** → **close → verify the
   original menu is visible again**. Record: run ID, dimensions, format, backend, and whether the
   compositor is a **shim or the original service**. **No real-unit performance claim.**

**Independent validation so far:** @coldos96 ran a clean-room Python reference check of the *format
semantics* — 7/7 PASS (exact bytes, round-trip with canonical padding, minimal final-row length,
truncated-input refusal, invalid-stride refusal, non-opaque alpha-loss refusal, visible-bit
corruption detected, pad/row bytes excluded). That validates the **semantics only**. Our C
implementation (`cp_surface_normalize.c`) additionally passes a host build (`-Werror`) + a one-shot
self-check (1 asymmetric BGRX/bottom-up frame + 3 refusals) on macOS arm64. **Neither is a
real-hardware result** — no real HMI/ILM/decoder/ARM guest exercised.
