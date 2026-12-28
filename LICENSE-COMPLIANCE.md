# License & provenance — cp_surface_adapter

This is a factual provenance record, not legal advice.

## 1. What this package contains and its licence

All source files in this package were written for the EntryNav1-CarPlay research project
and are the project's own work, licensed **GPL-3.0-only** (every file carries
`SPDX-License-Identifier: GPL-3.0-only`):

```
include/cp_surface_sink.h
src/cp_ilm_adapter_en1.c
src/cp_surface_sink_trace.c
src/cp_surface_sink_external.c
src/cp_surface_sink_ilm.c
examples/cp_surface_plugin_example.c
examples/cp_hash_plugin.c
test/cp_testgen.c
Makefile, test/run_conformance.sh
```

As the copyright holders of this code, the project is free to license and share it under
GPL-3.0-only. `LICENSE` is the verbatim GNU GPL v3.0 text.

## 2. Third-party interfaces (referenced, NOT bundled)

- **GENIVI/COVESA IVI LayerManagement (ILM) client API** — the `ilm` backend *calls*
  `ilm_init`, `ilm_surfaceCreate`, `ilm_layerAddSurface`, etc. These come from COVESA
  `wayland-ivi-extension` (ILM client, **Apache-2.0**, © BMW Car IT GmbH / NVIDIA). This
  package **bundles none of those headers or libraries**; the `ilm` backend is compiled
  only with `-DHAVE_ILM` against the target's own installed stack. Apache-2.0 is one-way
  compatible with GPL-3.0 (FSF), so building the GPL-3.0 `ilm` backend against the
  Apache-2.0 ILM client is fine.
- **EGL / OpenGL ES 2 / X11** — standard system libraries on the target, linked not
  bundled.
- No GENIVI/COVESA, EGL, or vendor headers are copied into this package.

## 3. What is deliberately NOT included

- **No BMW proprietary software** of any kind: no `HmiMain3D`, no Lua/views, no HMI
  artwork or resources, no ISO, no PSdZData / SWFL binaries, no firmware.
- **No authentication material**: nothing related to Apple MFi / iAP; the adapter does
  not perform or bypass device authentication.
- **No personal data**: no owner identity, e-mail, VIN, MAC, device serial or ECID, no
  diagnostic captures. Verified by scanning the sources before packaging.
- **No partner proprietary code**: no EntryNavLab (or other partner) source is bundled
  here. This package defines only *our* side of the interface.

## 4. Integration note for a partner (e.g. EntryNavLab)

Two clean integration paths, neither of which requires us to see or ship the partner's
internals:

1. **Plugin seam (recommended, no relicensing):** the partner builds their adapter as a
   shared object exporting `cp_surface_sink_plugin()` and we drive it via
   `--backend external --adapter <their.so>`. The GPL-3.0 code and the partner code stay
   as separate programs communicating across the documented `dlopen` boundary.
2. **Source integration:** if the partner instead copies these GPL-3.0 files into their
   own tree, the combined/derived work is subject to GPL-3.0. Whether that suits the
   partner's project licence is the partner's decision; we flag it rather than assume it.

The shared **800×480 conformance contract** (`test/CONFORMANCE.md`) is the neutral meeting
point: it fixes the input signal and manifest format, so both implementations can be
compared without either side exposing proprietary data.
