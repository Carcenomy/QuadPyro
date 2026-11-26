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
- **Fixed-point maths:** FIX.H (10) and VECMAT.H (46) are Watcom `#pragma aux` inline asm, plus
  FIX.ASM, VECMAT.ASM, DIV. Transliterate instruction for instruction to VC6 `__asm` so rounding
  (imul/shrd, idiv truncation, the sqrt and sin/cos/acos table code) is bit-identical. D1X's C
  versions are a cross-check only.
- **Random numbers:** gameplay calls `rand()` 80+ times (AI 32, fireball 31, laser 14...).
  Provide Watcom's generator (check the Open Watcom clib source), not MSVC's.
- **Time:** `timer_get_fixed_seconds()` (PIT based) becomes QPC to fix seconds; GAME.C's frame-time
  calculation and caps stay as written.
- **Input:** keyboard / mouse (mickeys) / joystick behind Parallax's BIOS API (key.c, mouse.c,
  joyc.c), fed from Win32/DirectInput (DX5); KCONFIG.C untouched.

## Layers
| Parallax | Ours |
|---|---|
| MAIN (game; not EDITOR, MED*, K* editor files, network/modem/serial/IPX) | compiled as is; net/modem stubbed |
| LIB/FIX, VECMAT, DIV asm | VC6 `__asm` transliteration |
| BIOS (key, mouse, joy, timer, DPMI) | Win32 platform layer, same API |
| CFILE, HOGFILE, PIGGY, BM, GAMEMINE/GAMESAVE | Parallax's, compiled (exact data load) |
| 3D + TEXMAP + RENDER.C drawing | QuadPyro NV1 renderer, reading Parallax's Segments/Objects/Vertices (fix -> double at the boundary) |
| 2D (canvas, fonts, bitblt; 6 asm files) | Parallax's C with asm replaced, into a system-memory 8-bit canvas, uploaded to the NV1 (cockpit, HUD, menus) |
| DIGI (low-level sound removed from the source release) | later: DirectSound (NV1 audio works under Windows) |

## Milestone 1: fly level 1 (user's choice)
Parallax physics, controls, wall collisions, doors and cockpit/HUD in level 1. Robots and weapons
are compiled in from the start (the code is too interlinked to leave out) but gated off until
flight is solid.

## Schedule (Wednesdays are Wub test nights)
- **Dec 2:** Parallax game code builds under VC6 (`/Zp1`, maths asm ported, stubs); loads level 1
  through Parallax's own loaders; renders a static view through the NV1 renderer on Wub.
- **Dec 9:** fly level 1: game loop, physics, collisions, doors; keyboard + mouse.
- **Dec 16:** cockpit/HUD via the 2D canvas; robots/weapons on if stable; free-flight performance
  pass (worst views, not a scripted path). GO / NO-GO for the showing.
- **Dec 16-22:** stability, minimal menu (start level 1), sound if time allows.

## Open items
- Watcom `rand()` algorithm: confirm from Open Watcom source.
- Free-flight worst cases for the renderer (the exit sequence was a fixed path).
- Sound route (DirectSound vs NV1 audio vs SB16) for later.
