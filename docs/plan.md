# QuadPyro plan and status

## Status (2026-11-25, overnight)
- Loaders (C, VC6) verified against the user's data: HOG, .txb, palette/fade table, IFF PBM, PIG
  tables + bitmaps + vclips + cockpits, compiled mine (ends exactly at the game data offset),
  polygon models. Formats: docs/formats.md.
- Stand-in (GDI, any PC): `tools\build.bat` -> `out\quadpyro.exe`. The whole level 1 end sequence
  runs from the original logic (MAIN/ENDLEVEL.C port) on a fixed time step: 22.7 s, flythrough ->
  lookback -> outside -> stopped -> panning -> chasing, with the full cockpit in the tunnel,
  letterbox after, tunnel/wall explosions with dynamic light, the mine blast, the exit model
  switching to its destroyed version, the chase to the station.
  - `quadpyro.exe -play DIR [-every N] [-dt S] [-size WxH]` writes frames + DIR\seq.log.
  - `quadpyro.exe` (window): P plays in real time; 1-5 fixed views; WASD/RF/arrows/QE fly.
  - `-quirk` turns on the original's software-renderer quirks (off by default, see below).
- Not yet: sound/music, the station model (STATION_ENABLED is off in the original too), robots and
  doors (game data section not loaded), the NV1 backend.

## Quirks deliberately not copied by default (`-quirk` restores them)
The user's steer (2026-11-25): Toastee's Ascent shows aberrations and slowness from duplicating
Descent's software-renderer quirks. Data and placement are faithful; renderer shortcuts are not.
- TERRAIN.C get_avg_light averages six faces with `(f+1)%5`, counting one face twice.
- LIGHTING.C apply_light updates only every other vertex per frame for bright lights (flicker).
- The original reads out of the height array at the far terrain edges (clamped here) and reads
  Segments[-2] when the flythrough reaches the exit side (aimed at the exit side here).
- Row/column 0 of the terrain light table are never set in the original (0 here).

## NV1 workload, measured on the stand-in (raw counts, 640x480, per frame, by state)
"texels" = per textured polygon, its screen bounding area capped at the texture size, summed.
"lit-varied" = textured polygons whose light differs by more than one fade level across the face.

| state | tex polys avg/max | texels avg/max | lit-varied avg |
|---|---|---|---|
| flythrough (cockpit) | 37 / 43 | 59.5k / 68.8k | 26 |
| lookback | 189 / 213 | 125.6k / 181.3k | 25 |
| outside | 326 / 414 | 245.8k / 363.2k | 109 |
| stopped | 355 / 414 | 214.7k / 217.5k | 161 |
| panning | 280 / 370 | 193.0k / 219.9k | 107 |
| chasing | 95 / 170 | 4.5k / 126.8k | 1 |

Terrain is most of the outside states: 450 triangles, each sampled separately. As 4x4-cell
quadratic patches (one whole 64x64 texture each, docs/formats.md) it would be ~16 patches and at
most 65.5k texels. Wub reference costs (notes/nv1-notes.md): upload ~0.16 us/texel, patch fixed
cost ~4-8 us (BTex) / ~18-19 us (QTex), curved QTex ~2x flat; CPU bake ~0.5 us/sample in quadbuild.

## Open questions for the user (the "firm discussion")
1. Lighting. Wub's NV1 cannot light per vertex in hardware (lit/beta classes are emulated by the
   Resource Manager, 60-300x slower). Most tunnel faces have varying light (headlight, explosions,
   mine flash). Options:
   a. bake light into each face's texture every frame (CPU ~0.5 us/texel: ~30 ms for the tunnel's
      60k texels);
   b. one light level per face, textures pre-shaded per level and cached (fast, faceted look);
   c. faces split into 2x2 or 4x4 sub-quads with a light level each (stepped Gouraud, cacheable);
   d. light only at load (static light, no headlight/explosion light) - the 3dfx-era look.
2. Curving wall panels (user's idea): Descent sides that are not planar are two triangles in the
   original; on the NV1 they can be one quadratic patch. Which sides to curve, and how much.
3. Cockpit on the NV1: the cockpit is a 320x200 bitmap with a transparent hole; at 640x480 it
   needs scaling or a hi-res cockpit (the HOG has hi-res screens; check the PIG for hi-res cockpits).

## How each part maps to the NV1
- Terrain: 4x4-cell blocks -> quadratic QTex patch each, light baked at load (static sun),
  mips by distance. Near-plane splitting (NVMath_SubdivideQSurf, SDK 3DVIEW sample).
- Tunnel/mine sides: quads; most map one 64x64 texture once; overlays merged once (TEXMERGE.C).
- Models: faces with arbitrary uvs -> per-face baked pow2 textures (static, cached); triangles as
  quads with a doubled corner, adjacent triangle pairs merged, 5+ gons split.
- Stars: points. Planet: one quad. Explosions: sprite quads.
- No Z-buffer: render list back to front (render.c), BSP order for models (SORTNORM), far-to-near
  terrain. The stand-in already draws in this order.

## Next steps
1. Game data section (GAMESAVE.C load_game_data): objects (robots, powerups, reactor, player
   start), walls/doors, triggers. Draw them in the mine view.
2. NV1 backend behind the same draw calls, once the lighting option is chosen.
3. Player flight + collision (physics, FVI with radius) for free play in the mine.
4. Sound/music (the user's NV1 audio path is the Win95 reason).

## DECISION 2026-11-25 (user): lighting = whatever is fastest
"I don't actually recall the walls lighting up ... in the original either", so the NV1 build uses
static light only, baked into cached textures at load (option d). No headlight, no explosion light
on walls, no per-frame bakes. The stand-in keeps dynamic light for reference.

## DECISION 2026-11-25 (user): director's cut end sequence
The shipped Descent 1 build defines SHORT_SEQUENCE (MAIN/ENDLEVEL.C:293), which ends the sequence
when the "stopped" state times out; EL_PANNING and EL_CHASING (the camera chases the ship toward the
station) are compiled out, and STATION_ENABLED is off. QuadPyro deliberately runs the full sequence
(stopped -> panning -> chasing) by default: "let's have the director's cut", since the sequence will
be the backbone of FirstWave's quad testing. The station model stays off, as in the source.

## Software baseline (-bench, tools\runbench.bat)
`quadpyro.exe -bench -size WxH`: timedemo of the sequence (every fixed step rendered, shown in a
640x480 GDI popup), per-state fps / render / present / texels to results\<host>\. Compare states,
not the total: chasing is ~44% of frames and nearly free. Deployed for Wub as quadpyro
20261125-224944 (the user copies DESCENT.HOG/PIG into the folder; never staged).

## Target: Voodoo reference (user's 2024 capture, youtu.be/fQ4yLng69kE at 7:11)
Compaq Presario 7222 (1996): Pentium 200 MMX **OverDrive** (upgrade chip with its own voltage
regulator in an older board without split-voltage support), S3 Trio64V+ 2MB + 3dfx Voodoo 4MB,
Win95 OSR2.5, Descent 1 (3dfx). Not like for like with Wub (native P200MMX on a Full Yes 430VX):
same CPU core, but per the user Wub is architecturally far stronger (faster cache, stronger
chipset). So the CPU side favours Wub; the gap to close is the graphics card. FPS read off the
in-game counter in the capture (shipped short sequence):
| part | fps |
|---|---|
| gameplay just before the exit | ~59 (capped) |
| tunnel flythrough (cockpit, wall explosions) | 39-47 |
| hand-over to the outside view | 6-12 for ~1 s (looks like a load stall) |
| outside: ship emerging, mine blast | 17-30 |
| stopped: far shot of hill and Earth | 35-36 ("level end" target) |
User (2026-11-25): getting close to these, especially ~35 fps at level end, would be "very good shape".

## Stand-in on Wub (quadpyro 20261125-231235, -bench; 2nd DirectDraw run of each size)
Confirms the stand-in is a correctness reference, not a software baseline: its per-pixel double
divide + floor() + % costs ~4 us per drawn pixel on the P200 (render scales ~4.5x from 320x200 to
640x480). The real software baseline is Descent's own renderer on Wub.
| state | 320x200 fps (render ms) | 640x480 fps (render ms) | Voodoo fps |
|---|---|---|---|
| flythrough | 5.09 (191) | 1.14 (856) | 39-47 |
| lookback | 4.32 (226) | 0.95 (1015) | (hand-over 6-12) |
| outside | 4.44 (220) | 1.15 (848) | 17-30 |
| stopped | 6.09 (159) | 1.69 (569) | 35-36 |
| panning | 7.49 (129) | 2.27 (417) | - (cut in the shipped game) |
| chasing | 26.67 (32) | 14.71 (44) | - |
Present: DirectDraw 8bpp worked on Wub at both sizes (320x200x8 1:1, 640x480x8 1:1): 5.0 / 24.1 ms
(~12.7 MB/s). GDI: 15.8 / 34.5 ms. Texels per frame (NV1 workload, counted): flythrough 33k / 60k,
outside 99k / 268k, stopped 74k / 215k at 320x200 / 640x480.

## NV1 native renderer (2026-11-26): src/nr.c, nvdev.c, ntex.c, nmain.c
Built from scratch for the NV1 (not a port of RENDER.C). out\quadpyro.exe runs it in software
simulation (-nvsim, frames + workload counts on any PC); out\qpnv1.exe (/DQP_NV1, NVLIB; imports
NVAPI.dll from the NV1 driver, like duke3d_nv1.exe) runs it on the card (-nv1). Bench:
tools\runnv1.bat on Wub -> results\<host>\quadpyro_nv1_*.log (per state: fps, period, CPU in draw
calls via RDTSC, wait for the card, relight ms, QTex/BTex counts, texels, fill, cost-model ms).
- Every surface is a 3x3 quadratic patch (QTex), flat ones go as BTex. Mine sides curve where panels
  meet at under 20 deg (Hermite edge midpoints from the neighbouring panel edges): the exit tunnel's
  incline rounds off. Terrain = 2x2-cell patches through the heightfield's own vertices.
- Splits only along the axis whose depth ratio exceeds 1.5 (perspective), culls pieces outside the
  frustum or facing away at every split level, texel count per axis from screen size (rip-maps,
  0.5 texels/px default), light baked into stored texels.
- Cockpit and letterbox bars drawn into both buffers once; 3D clipped to its window after that.
- With the camera still in the tunnel in outside states: outside drawn clipped to the exit
  opening's screen box, then the tunnel over the full window (2x2 hill patches are culled whole,
  their back sides would otherwise land on the tunnel).

### FINDING: "static light only" makes the escape tunnel black
The tunnel's level (static) light is ~0.016 of full on every corner of segments 274-284: in the
original the tunnel is lit only by object lights (the ship's own glow, the wall explosions,
LIGHTING.C set_dynamic_light). Option d as decided left it pitch black in the sim. So the NV1
renderer now relights a side only when one of its corners' light changes (static + object light,
quantised to quarter fade rows), with an integer loop over a stored palette-index image (one fade
lookup per texel) and lazy rebuild of its reduced levels. Sim: ~47 sides relit per frame, 0.38 ms
per frame on the build PC; Wub's figure is the bench's relight column. -staticlight keeps the
decided level-light-only mode; runnv1.bat benches both. Default = dynamic until the user decides.

## DECISION 2026-11-26 (user): 640x400 parked
640x400x16 would cut NV1 time (~25% in quadbuild's 2026-11-22 test) and suits Descent (exact 2x of
320x200 art and cockpit), but the same test hard-locked Wub. QuadPyro now always sets a hardware clip
and never sends points beyond +-2040 px, which addresses the suspected cause (unproven). User: leave
it for much later; 640x480 is stable and quick enough. If revisited: opt-in script only, requiring the
desktop already at 640x400x16, 4:3 pixel-aspect correction, cockpit/letterbox at 2x.

## DECISION 2026-11-26 (user): static light ditched
Wub runs 212122 / 213147 compared level light only (-staticlight) with dynamic light lit while
streaming: static was ~2-4 fps faster in the tunnel only, and the escape tunnel is black without
the object lights. User: "darkness is great but it's no good for us". The option is removed; walls
and model faces always carry the original's object lights (LIGHTING.C set_dynamic_light).
This supersedes the 2026-11-25 option-d decision above.
