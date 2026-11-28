# Descent 1 data formats (verified against the user's DESCENT.HOG / DESCENT.PIG)

Source of truth: the original Parallax source in `refs/descent` (the videogamepreservation clone).
D1X-Rebirth (`refs/d1x-rebirth_v0.58.1-src`) is a cross-check only; it targets modern hardware and Linux.

Data: registered Descent 1.4/1.5. `DESCENT.HOG` 9,934,912 bytes, 188 files (27 levels + 3 secret,
hi-res "h" screens, `d1_3dfx.ver`). `DESCENT.PIG` 4,920,305 bytes. Copies in `refs/descent-data`
(not in git, never distributed).

## HOG (CFILE/CFILE.C)
"DHF", then per file: name char[13], size int32 LE, data. No directory.

## Encrypted text: .txb (MAIN/TEXT.C, MAIN/ENDLEVEL.C)
Per byte except the newline: rotate left 1, XOR 0xD3 (BITMAP_TBL_XOR, MAIN/COMPBIT.H), rotate left 1.

## PIG (MAIN/PIGGY.C piggy_init, MAIN/BM.C bm_read_all)
- int32 Pigdata_start
- game tables: raw struct dumps, **1-byte packing** (Watcom, no /zp flag). Sizes from
  `tools/probe/structsize.bat`, which compiles the original headers with `#pragma pack(1)`:
  bitmap_index 2, tmap_info 26, vclip 82, eclip 130, wclip 66, robot_info 486, jointpos 8,
  weapon_info 115, powerup_type_info 16, polymodel 734, player_ship 132.
  Array maxima: MAX_TEXTURES 800, MAX_SOUNDS 250, VCLIP_MAXNUM 70, MAX_EFFECTS 60,
  MAX_WALL_ANIMS 30, MAX_ROBOT_TYPES 30, MAX_ROBOT_JOINTS 600, MAX_WEAPON_TYPES 30,
  MAX_POWERUP_TYPES 29, MAX_GAUGE_BMS 80, MAX_POLYGON_MODELS 85 (MAIN's header; LIB has 300),
  MAX_OBJ_BITMAPS 210, N_COCKPIT_BITMAPS 4, MAX_OBJTYPE 100, MAX_CONTROLCEN_GUNS 4.
- then GameBitmapXlat: ushort[MAX_BITMAP_FILES = 1800]
- CHECK: the walk in `tools/py/pigwalk.py` ends at 519,590; + 3,600 = 523,190 = Pigdata_start. Exact.
- Contents: NumTextures 584, effects 55, wall anims 26, robots 24, joints 500, weapons 30,
  powerups 28, polygon models 78. Player ship = model 43, exit = 41, destroyed exit = 42.
  Num_vclips reads 0 (unexplained; the vclip array itself is still there).
- at Pigdata_start: int32 N_bitmaps (1555), int32 N_sounds (98), DiskBitmapHeader[N] (17 bytes:
  name[8], dflags, width, height, flags, avg_color, offset int32; DBM_FLAG_LARGE adds 256 to width;
  DBM_FLAG_ABM = animated, frame in dflags & 63), DiskSoundHeader[N] (20 bytes), then data.
  Bitmap data at offset + header_size + 8 + Pigdata_start; BM_FLAG_RLE marks RLE bitmaps.

## Polygon models (3D/INTERP.ASM; the original 3D library is assembly)
Bytecode, 16-bit opcodes, offsets relative to the opcode:
0 EOF; 1 DEFPOINTS (n @2, vms_vector[n] @4); 7 DEFP_START (n @2, start @4, vectors @8);
2 FLATPOLY (n @2, point @4, normal @16, colour @28, ushort verts[n] @30 padded to odd count);
3 TMAPPOLY (as FLATPOLY with bitmap @28, then uvl[n] of 12 bytes each);
4 SORTNORM (normal @4, point @16, front ofs @28, back ofs @30; 32 bytes);
5 RODBM (36 bytes); 6 SUBCALL (object @2, position @4, offset @16; 20 bytes); 8 GLOW (4 bytes).
Faces by vertex count, all 78 models: 3: 1443, 4: 1112, 5: 273, 6: 84, 7: 30, 8: 7, 9: 2, 10: 1
(49% triangles). Exit (41): 15 tri / 38 quad / 13 larger. Ship (43): 79 tri / 90 quad / 50 larger.

## Level 1 exit scene (level01.txb, decoded; parser MAIN/ENDLEVEL.C load_endlevel_data)
    moon01.bbm      terrain texture (PBM 64x64)
    lev01ter.bbm    height map (PBM 16x16 -> 15x15 cells)
    5,10            exit point on the height map
    1               exit heading
    earth.bbm       planet (PBM 64x64)
    205,0           planet position
    200             planet size
    90,40           station position
Terrain cells map 1/4 of the texture each (MAIN/TERRAIN.C draw_cell: u, v = i/4, j/4), so a 4x4
block of cells maps the whole 64x64 texture once.

## HMI songs (*.hmp in DESCENT.HOG; 27 songs; checked 2026-11-28, player in src/d1/qpsound.c)
- "HMIMIDIP" at 0; int32 track count at 0x30; int32 ticks per second at 0x38 (120 in every song);
  int32 song length in seconds at 0x3c (matches the last event time to ~1 s; game22 has ~10 s spare).
- Tracks from 0x308: int32 track number, int32 length including this 12-byte header, int32 0, events.
- Event: delay in 7-bit groups, least significant first, the LAST byte has bit 7 SET (the reverse of
  standard MIDI); then a full status byte (no running status) and its data; FF meta events use a
  standard MIDI length. Controllers 109-111 (0x6d-0x6f) carry HMI loop markers with values > 127.

