# QuadPyro plan (2026-11-25)

## The scene (MAIN/ENDLEVEL.C states)
1. EL_FLYTHROUGH: auto-flight out through level 1's exit tunnel (mine segments).
2. EL_LOOKBACK / EL_OUTSIDE / EL_STOPPED / EL_PANNING / EL_CHASING: outside. Stars, planet
   billboard, terrain, exit structure (model 41 -> 42 when the mine blows), ship (43), explosions.

## How each part maps to the NV1 (costs from notes/nv1-notes.md, measured on Wub)
- Terrain: 16x16 height map, 15x15 cells; a 4x4 cell block maps the 64x64 texture exactly once,
  so one quadratic QTex patch per block (~16 patches). Lighting is static (TERRAIN.C
  build_light_table): bake lit textures per block at load, with mips for distance. Upload is the
  cost: 4096 texels x 0.16 us = 0.65 ms per full-size patch. Camera flies low: near-plane
  splitting (NVMath_SubdivideQSurf, SDK 3DVIEW sample).
- Tunnel: segment sides are quads with per-corner uv/light; most map one 64x64 texture once.
  Static light again -> per-side baked textures cached in RAM, mips by screen size; the CPU only
  streams per frame (Duke's killer was per-frame baking on top of streaming). Overlay textures
  (tmap_num2) composited once at load (cf. MAIN/TEXMERGE.C).
- Models: faces are polygons with arbitrary uvs into a bitmap, so each face gets its own baked
  pow2 texture (static, cached). Triangles draw as quads with a doubled corner; 5+ gons split into
  quads; adjacent triangle pairs may merge to cut the per-patch fixed cost (~4-8 us BTex).
- Stars: points. Planet: one billboard quad. Explosions: sprite quads (vclips).
- No Z-buffer: painter's order. Terrain back-to-front by block, models by SORTNORM BSP as the
  original does; the tunnel by segment traversal order (render.c's portal walk).

## Steps
1. Loaders in C (VC6): HOG, txb, PBM/ILBM (IFF), PIG bitmaps (incl. RLE), palette, compiled mine
   (load_mine_data_compiled[_new]), polymodels. Verify against the Python probes.
2. GDI stand-in viewer (software, any PC): terrain + planet + exit model from a fixed camera,
   frame dumps, like quadbuild's stand-in.
3. The ENDLEVEL camera path (exit side, flythrough, chase) driving the stand-in: the whole
   sequence as a deterministic replay with a fixed timestep = the benchmark.
4. NV1 backend: QTex/BTex patches with RGB555 baked textures, timing via qbprof-style log.
5. Tunnel rendering. Then sound/music if wanted.
