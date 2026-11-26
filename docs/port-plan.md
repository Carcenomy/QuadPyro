# QuadPyro: Descent 1 on the NV1 (port plan, 2026-11-26)

QuadPyro becomes Descent 1 (v1.5) running on the NV1 under Win95, using the renderer frozen as
FirstWave's quads test (tag `nv1-quads-223451`). Target: the **Dec 22 showing**. QuadBuild is retired.

## Rule: gameplay exact, visuals free
Parallax's game code is compiled near-verbatim, fixed-point and all; we replace only what sits
under it (maths asm, platform, rendering, sound). Visuals may stray to suit the NV1. Anything that
changes gameplay needs a measured performance reason and the user's OK (none expected: D1's logic
ran on 486s; rendering was always the cost).

## Exactness checklist
- **Struct packing:** Watcom built with byte packing (CONFIG.C / DIGI.C / DIGICOMP.C force
  `pack(4)` explicitly). The game freads whole structs: build Parallax code with `/Zp1`, keep their
  explicit `pack(4)` blocks.
- **char signedness:** Watcom's plain `char` is unsigned (its -j makes it signed); VC6's is signed.
  Build Parallax code with `/J`.
- **Fixed-point maths (done 2026-11-26, bit-exact):** FIX.ASM and VECMAT.ASM are not rewritten:
  Parallax's own files are assembled by JWasm with only their exported names renamed X -> _wc_X
  (tools/d1math.py), and generated naked wrappers load the registers exactly as each `#pragma aux`
  says. The five pragma-bodied inlines (fixmul, fixdiv, fixmuldiv, vm_vec_make, vm_angvec_make) are
  in src/d1/d1inline.c, the same instructions. `tools/mathtest.py` builds src/d1/mathtest.c twice
  (Open Watcom 2 against untouched refs headers and asm, and VC6 against the port) and diffs every
  result: 150,000 iterations, 9,249,447 lines, identical. vm_vec_avg4 and vm_vector_2_matrix_norm
  are assembled out in the original (AVG4_ENABLED = V2MN_ENABLED = 0) and stay out.
- **Divide faults:** INFERNO.C calls `div0_init(DM_ERROR)` and nothing registers a callback or
  saturation entry, so in the shipped game a divide fault crashed. The port does the same: DIV0 is
  stubbed in qpcompat.c and fixdiv is a plain idiv. Nothing is saturated because nothing ever was.
- **Random numbers:** gameplay calls `rand()` 80+ times (AI 32, fireball 31, laser 14...).
  Watcom's is the ANSI C example LCG: `seed = seed * 1103515245 + 12345; return (seed >> 16) & 0x7fff`,
  default seed 1, RAND_MAX 32767 (verified 2026-11-26: Open Watcom 2 clib, 12 values from seed 1 and
  srand(1234) match). MSVC's differs (214013 / 2531011): the port supplies its own rand/srand.
- **Time:** `timer_get_fixed_seconds()` (PIT based) becomes QPC to fix seconds; GAME.C's frame-time
  calculation and caps stay as written.
- **Input:** DirectInput (DX5), as the 3dfx Windows port did: keyboard, mouse (relative mickeys),
  joystick, behind Parallax's BIOS API (key.c, mouse.c, joyc.c); KCONFIG.C and CONTROLS.C untouched.
- **Reference build:** d1bench (Code/d1bench) is the same Parallax source built with Open Watcom on
  Wub. It answers exactness questions directly (rand(), maths results) rather than by inference.

## Layers
| Parallax | Ours |
|---|---|
| MAIN (game; not EDITOR, MED*, K* editor files, network/modem/serial/IPX) | compiled as is (a few marked patches in tools/d1patches.py); IPX "not installed" |
| LIB/FIX, VECMAT asm | Parallax's asm unchanged (renamed), register wrappers; verified bit-exact |
| 3D lib asm (transforms, projection, clip codes, clipper, polygon-model interpreter) | Parallax's asm unchanged (renamed), wrappers + outward thunks (tools/d1math.py). Kept because gameplay reads it: RENDER.C's traversal fills Ordered_rendered_object_list (homing targets, LASER.C) and Automap_visited |
| `#pragma aux` bodies in C files (2D blits, FVI oflow_check, ...) | the same instructions as naked VC6 functions (tools/d1inl.py) |
| DIV asm | stubbed (the game ran it in crash-on-fault mode) |
| BIOS/KEY.C | Parallax's, int 9 handler turned into a scancode feed (DirectInput codes are set-1 scancodes) |
| BIOS rest (mouse, joy, timer, DPMI, IPX) | src/d1/qpplat.c: QPC timer; mouse/joystick absent until DirectInput |
| CFILE, HOGFILE, PIGGY, BM, GAMEMINE/GAMESAVE | Parallax's, compiled (exact data load) |
| 2D C + memory-only asm (LINEAR, LBITBLT, SCALEA) | Parallax's (asm unchanged, renamed); every mode's screen is a memory buffer (GR.C patched); VGA/VESA/mode X stubbed |
| TEXMAP (draw_tmap, draw_tmap_flat, gr_upoly_tmap) | the NV1 seam: src/d1/qptmap.c -> qpnv.c -> src/nvdev.c (SIM or NV1) |
| DIGI (low-level sound removed from the source release) | later: DirectSound (NV1 audio works under Windows) |

## Status (2026-11-27)
- Everything links: out/d1game.exe (NV device in software, any PC) and out/d1nv1.exe (NV1).
  `python -I tools\d1port.py` then `python -I tools\d1link.py`.
- `-timedemo DESCENT.DEM` plays the stock demo through NEWDEMO, one recorded frame per rendered
  frame, and prints raw numbers (also timedemo.log). Build PC, SIM: 1572 frames, 96.326 recorded s,
  108928 / 13698 / 44134 tmap / flat / upoly calls, identical run to run.
- Drawing is stage 1: flat-shaded triangle fans of the polygons Parallax's 3D lib has already
  clipped (geometry check; -nvdump N writes a frame). Build 20261127-020805 has d1nv1.exe +
  rund1.bat for the first Wub numbers (Parallax's CPU cost on the P200 + solid triangles).
- Not yet: textures, 2D (cockpit/HUD/menus) on screen, DirectInput, sound.

## Renderer bridge design (next)
Full speed comes from the tunnel run's path (quadratic patches over baked side/face textures,
indexed+lit streaming, mip levels). That path needs whole, unclipped polygons, so the bridge sits
at g3_draw_tmap / g3_check_and_draw_tmap (generated wrappers), not at draw_tmap:
- the check keeps Parallax's own backface test (g3_check_normal_facing, asm); the point rotation,
  codes and RENDER.C's traversal stay Parallax's, so everything gameplay reads is unchanged;
- mine sides: per-side baked texture (tmap_num + tmap_num2 merged, as prepare_side), lit per vertex
  from the uvl light Parallax computed this frame (dynamic lighting kept), drawn with emit();
- polygon models: the interpreter (INTERP.ASM) calls g3_draw_tmap internally; route
  g3_draw_polygon_model to the compiled-model path (model.c) once its data source is Parallax's
  Polygon_models; until then the asm path through the seam;
- sprites/rods/spheres: g3_draw_bitmap, g3_draw_rod_tmap, g3_draw_sphere to nvd patches;
- 2D: menus/cockpit/HUD from the memory screen, uploaded as a cutout texture over the 3D.

## Milestone 1: fly level 1 (user's choice)
Parallax physics, controls, wall collisions, doors and cockpit/HUD in level 1. Robots and weapons
are compiled in from the start (the code is too interlinked to leave out) but gated off until
flight is solid.

## Testing: demos as the timedemo
Descent's demo system (NEWDEMO.C) records object positions and events per frame, so playback needs
the loaders, the game's data structures, effects and the renderer, but not physics, AI or input.
- **Timedemo mode:** play every recorded frame as fast as possible, logging the same per-frame and
  per-state stats as QuadPyro's bench (fps, submit/wait, CPU sections). runbench-style script.
- **Demos:** stock demos if the user has them (none in DESCENT.HOG), and a level 1 flythrough the
  user records in the real game. The same demo through d1bench gives the software baseline on
  identical content.
- **Gameplay exactness (later):** record controls + frame times instead of positions, replay through
  both d1bench and the port, compare object state per frame. Drift = a non-exact routine.

## Schedule (Wednesdays are Wub test nights)
- **Dec 2:** Parallax game code builds under VC6 (`/Zp1`, maths asm ported, stubs); loads level 1
  through Parallax's own loaders; **plays a level 1 demo** through the NV1 renderer on Wub (timedemo).
- **Dec 9:** fly level 1: game loop, physics, collisions, doors; DirectInput keyboard + mouse.
- **Dec 16:** cockpit/HUD via the 2D canvas; robots/weapons on if stable; free-flight performance
  pass (worst views, not a scripted path). GO / NO-GO for the showing.
- **Dec 16-22:** stability, minimal menu (start level 1), sound if time allows.

## Open items
- Demos: stock DESCENT.DEM (Destination Saturn 1.4a; WHS share /refs/DESCENT.DEM, 2.2 MB) is demo
  version 13, registered, starts on **level 10** with a fresh ship: playable by 1.5, used for Dec 2.
  Recorded on a brutal difficulty: the player gets hammered, with cockpit and external (death)
  views, projectiles and robots everywhere. A near worst case for object/sprite/effect load and
  view changeovers: the stress test, alongside the user's calmer level 1 run.
  Still wanted: the user's level 1 recording (game version 1.5).
- Destination Saturn Edge 3D/Win95 (PyroTechnix, 1995; share /refs/DestSat) builds its own NV1 patches,
  incl. litBTM (texture + beta = hardware lighting?) and spriteBTM: extract the graphs (notes/nv1-notes.md).
- Free-flight worst cases for the renderer (the exit sequence was a fixed path).
- Sound route (DirectSound vs NV1 audio vs SB16) for later.
