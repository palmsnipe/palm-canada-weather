These synthetic, non-interlaced PNGs exercise the radar decoder without a
network dependency. Each scanline uses PNG filter 0 and zlib compression.

- `basemap.png`: 154×94 RGB, solid `(145, 145, 145)`.
- `radar-half.png`: 77×47 RGBA, transparent white except for one opaque
  `(225, 0, 0)` pixel at `(10, 10)`.
- `radar-half-next.png`: 77×47 RGBA with a blue run from `(5, 5)` to `(7, 5)`
  and a blue pixel at `(76, 46)`, for testing changes at the right and bottom edges.
- `radar-full.png`: the red pixel from `radar-half.png` on a 154×94 canvas,
  for full-resolution compositing.

The legacy cache test decodes eleven overlays with a 64 KiB allocation budget,
checks every rendered pixel against the shared basemap, and frees the cache.
The transition test verifies that legacy playback only redraws changed cells
and restores the original full-resolution map when rain clears. The full-resolution
test uses a larger budget to cover the ARM drawing path.
