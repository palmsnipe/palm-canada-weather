These synthetic, non-interlaced PNGs exercise the radar decoder without a
network dependency. Each scanline uses PNG filter 0 and zlib compression.

- `basemap.png`: 154×94 RGB, solid `(145, 145, 145)`.
- `radar-half.png`: 77×47 RGBA, transparent white except for one opaque
  `(225, 0, 0)` pixel at `(10, 10)`.
- `radar-full.png`: the same overlay at 154×94, for full-resolution compositing.

The legacy cache test decodes eleven overlays with a 64 KiB allocation budget,
checks every rendered pixel against the shared basemap, and frees the cache.
The full-resolution test uses a larger budget to cover the ARM drawing path.
