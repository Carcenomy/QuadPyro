# THE COMPUTER CODE CONTAINED HEREIN IS THE SOLE PROPERTY OF PARALLAX
# SOFTWARE CORPORATION ("PARALLAX").  PARALLAX, IN DISTRIBUTING THE CODE TO
# END-USERS, AND SUBJECT TO ALL OF THE TERMS AND CONDITIONS HEREIN, GRANTS A
# ROYALTY-FREE, PERPETUAL LICENSE TO SUCH END-USERS FOR USE BY SUCH END-USERS
# IN USING, DISPLAYING,  AND CREATING DERIVATIVE WORKS THEREOF, SO LONG AS
# SUCH USE, DISPLAY OR CREATION IS FOR NON-COMMERCIAL, ROYALTY OR REVENUE
# FREE PURPOSES.  IN NO EVENT SHALL THE END-USER USE THE COMPUTER CODE
# CONTAINED HEREIN FOR REVENUE-BEARING PURPOSES.  THE END-USER UNDERSTANDS
# AND AGREES TO THE TERMS HEREIN AND ACCEPTS THE SAME BY USE OF THIS FILE.
# COPYRIGHT 1993-1998 PARALLAX SOFTWARE CORPORATION.  ALL RIGHTS RESERVED.
# QuadPyro: derived from Parallax's Descent 1.5 source; see LICENSE.
"""Every change to Parallax's Descent 1.5 source for the VC6 port, with the reason.

Rule (docs/port-plan.md): gameplay exact. A patch may change how code compiles or what sits under it
(maths asm, platform, rendering, sound), never what the game computes.

PATCHES: (path relative to the source root, old text, new text, expected count or None for any >= 1).
REGEX:   (path, regex (re.M | re.S), replacement, expected count or None).
VOID_FUNCS: (path, function): functions defined `void` but declared without a type in a header
  (implicit int) or called before their definition. Watcom warned, VC6 errors (C2371). The fix adds
  `void` to header declarations and inserts the definition's own header as a prototype after the
  file's last #include. Return values are never used, so nothing computed changes.
Force-included into every file: src/d1/qpcompat.h (DOS keywords, REGS/int386 that log and do nothing,
  find_t on FindFirstFile, Watcom's rand()).
"""

PATCHES = [
    # ---- credits: QuadPyro's lines (src/d1/qpcredit.c) after Parallax's credits.txb, same markup ----
    ('MAIN/CREDITS.C', '\t\t\t} else\t{\n\t\t\t\t//fseek( file, 0, SEEK_SET);',
     '\t\t\t} else if (qp_credit_line(buffer[buffer_line])) {\t/* qp: our lines after Parallax\'s */\n\t\t\t} else\t{\n\t\t\t\t//fseek( file, 0, SEEK_SET);', 1),
    # ---- the kill matrix (network scores): Parallax's plain prompt, not the one offering Print Screen
    # (string 552 'Press any key to continue (Print Screen to save screenshot)'; 444 is 'Press any key or
    # button to continue...'). The user, 2026-11-29: scrub the screenshot text, nothing else.
    ('MAIN/KMATRIX.C', 'TXT_PRESS_ANY_KEY2', 'TXT_PRESS_ANY_KEY', 2),
    # ---- TICKER: the BIOS tick count at 0x46C (DOS/4GW flat memory) is an access violation on Win32
    # (Wub 185012: ESC in a network game, multi_menu_poll's 1/18 s wait). qp_ticker (qpplat.c): the same
    # 18.2065 Hz count from the Win32 clock. Also NETWORK.C's srand when starting a game, JOYDEFS, the UI.
    ('BIOS/TICKER.C', '#define TICKER (*(volatile int *)0x46C)', '#define TICKER qp_ticker()\t/* qp: was the BIOS count at 0x46C */', 1),
    ('BIOS/TIMER.H', '#define TICKER (*(volatile int *)0x46C)', '#define TICKER qp_ticker()\t/* qp: was the BIOS count at 0x46C */', 1),
    ('LIB/LIBRARY.H', '#define TICKER (*(volatile int *)0x46C)', '#define TICKER qp_ticker()\t/* qp: was the BIOS count at 0x46C */', 1),
    ('LIB/TIMER.H', '#define TICKER (*(volatile int *)0x46C)', '#define TICKER qp_ticker()\t/* qp: was the BIOS count at 0x46C */', 1),
    ('PSLIB/LIBRARY.H', '#define TICKER (*(volatile int *)0x46C)', '#define TICKER qp_ticker()\t/* qp: was the BIOS count at 0x46C */', 1),
    ('UI/FILE.C', '#define TICKER (*(volatile int *)0x46C)', '#define TICKER qp_ticker()\t/* qp: was the BIOS count at 0x46C */', 1),
    ('UI/LISTBOX.C', '#define TICKER (*(volatile int *)0x46C)', '#define TICKER qp_ticker()\t/* qp: was the BIOS count at 0x46C */', 1),
    ('UI/MOUSE.C', '#define TICKER (*(volatile int *)0x46C)', '#define TICKER qp_ticker()\t/* qp: was the BIOS count at 0x46C */', 1),
    ('UI/SCROLL.C', '#define TICKER (*(volatile int *)0x46C)', '#define TICKER qp_ticker()\t/* qp: was the BIOS count at 0x46C */', 1),
    ('UI/WINDOW.C', '#define TICKER (*(volatile int *)0x46C)', '#define TICKER qp_ticker()\t/* qp: was the BIOS count at 0x46C */', 1),
    # ---- our title card after Parallax's logo (src/d1/qptitle.c) ----
    ('MAIN/INFERNO.C', '\tInitArgs( argc,argv );', '\tInitArgs( argc,argv );\n\tqp_first_start();\t/* qp: game files there? DESCENT.SOW baked if missing (qpfirst.c) */', 1),
    ('MAIN/INFERNO.C', '\t\tshow_title_screen( "logo.pcx", 1 );', '\t\tshow_title_screen( "logo.pcx", 1 );\n\t\tqp_title_nv1();\t/* qp */', 1),
    # ---- default controls (user, 2026-11-28): W/S accelerate/reverse, A/D slide left/right, Space/C
    # slide up/down (keypad keys kept as the second keys); secondary fire off Space (the right mouse
    # button); keyboard and mouse by default. New pilots only: a .PLR keeps its own settings ----
    ('MAIN/KCONFIG.C', '{0xc8,0x48,0xd0,0x50,0xcb,0x4b,0xcd,0x4d,0x38,0xff,0xff,0x4f,0xff,0x51,0xff,0x4a,0xff,0x4e,0xff,0xff,0x10,0x47,0x12,0x49,0x1d,0x9d,0x39,0xff,0x21,0xff,0x1e,0xff,0x2c,0xff,0x30,0xff,0x13,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xf,0xff,0xff,0xff,0xff,0xff},', '{0xc8,0x48,0xd0,0x50,0xcb,0x4b,0xcd,0x4d,0x38,0xff,0x1e,0x4f,0x20,0x51,0x39,0x4a,0x2e,0x4e,0xff,0xff,0x10,0x47,0x12,0x49,0x1d,0x9d,0xff,0xff,0x21,0xff,0x11,0xff,0x1f,0xff,0x30,0xff,0x13,0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xf,0xff,0xff,0xff,0xff,0xff},', 1),
    ('MAIN/KCONFIG.C', 'ubyte Config_control_type = 0;', 'ubyte Config_control_type = CONTROL_MOUSE;	/* qp: keyboard and mouse */', 1),
    ('MAIN/CONFIG.C', '\tConfig_control_type = 0;\n', '\tConfig_control_type = CONTROL_MOUSE;	/* qp: keyboard and mouse */\n', 1),
    # ---- the model viewer (src/d1/qpview.c): -qpview runs it instead of the menus ----
    ('MAIN/INFERNO.C', '\tbuild_mission_list(0);\t\t// This also loads mission 0.', '\tbuild_mission_list(0);\t\t// This also loads mission 0.\n\tif (qp_view_main()) exit(0);\t/* qp: the model viewer; exit() runs atexit (NvClose), skipping the order screen */', 1),
    # ---- palette flashes: gr_palette_step_up's DAC writes are marked, so the NV1 2D layer can keep
    # the static cockpit on the un-flashed palette (src/d1/qpover.c) ----
    ('2D/PALETTE.C', '\tlast_b = b;\n\n\toutp( 0x3c6, 0xff );', '\tlast_b = b;\n\n\tqp_dac_flashing = 1;	/* qp */\n\toutp( 0x3c6, 0xff );', 1),
    ('2D/PALETTE.C', '\t}\n}\n\nvoid gr_palette_clear()', '\t}\n\tqp_dac_flashing = 0;	/* qp */\n}\n\nvoid gr_palette_clear()', 1),
    # ---- exit sequence, outside: the 3D canvas is cleared to black, then stars, satellite, terrain;
    # on the NV1 the clear keys the canvas as 3D (255) and clears that area of the frame to black ----
    ('MAIN/ENDLEVEL.C', '\tgr_clear_canvas(BM_XRGB(0,0,0));\n\n\tg3_start_instance_matrix(&vmd_zero_vector,&surface_orient);', '\tqp_clear_3d_canvas();	/* qp: was gr_clear_canvas(BM_XRGB(0,0,0)) */\n\n\tg3_start_instance_matrix(&vmd_zero_vector,&surface_orient);', 1),
    # ---- briefing robots: draw_model_picture renders into a temporary canvas and copies it into the
    # briefing window afterwards; the NV1 draws as it goes, so the canvas is placed there first ----
    ('MAIN/POLYOBJ.C', '\tgr_set_current_canvas(temp_canv);\n\tgr_clear_canvas( BM_XRGB(0,0,0) );\n',
     '\tgr_set_current_canvas(temp_canv);\n\tgr_clear_canvas( BM_XRGB(0,0,0) );\n\tqp_model_picture(temp_canv, save_canv);	/* qp */\n', 1),
    # ---- sound: HMI's WORD is unsigned (DIGI.C tests handles against 0xffff and _MAX_VOICES) ----
    ('LIB/NO_SOS.H', 'typedef short WORD;', 'typedef unsigned short WORD;	/* qp: HMI\'s WORD */', 1),
    ('MAIN/DIGI.C', '#include "no_sos.h" //Added by KRB', '#include "no_sos.h" //Added by KRB\n#include "qpsos.h"	/* qp: the SOS calls DIGI.C makes */', 1),
    # ---- BIOS/KEY.C: Parallax's keyboard code kept; its int 9 handler becomes a function our input
    # layer feeds raw scancode bytes (DirectInput keyboard codes are set-1 scancodes). Only the
    # hardware access goes: port 0x60 read, port 0x61/PIC acknowledge, BIOS data area, vector hooks.
    ('BIOS/KEY.C', 'void __interrupt __far key_handler()', 'void key_handler(unsigned char qp_sc)', 1),
    ('BIOS/KEY.C', 'int key_checkch()\n{', 'int key_checkch()\n{\n\tint qp_pumped = (qp_pump(), 0);	/* qp: Windows messages (the keyboard) and the 2D screen */', 1),
    ('BIOS/KEY.C', 'int key_inkey()\n{', 'int key_inkey()\n{\n\tint qp_pumped = (qp_pump(), 0);	/* qp: Windows messages (the keyboard) and the 2D screen */', 1),
    ('BIOS/KEY.C', 'int key_inkey_time(fix * time)\n{', 'int key_inkey_time(fix * time)\n{\n\tint qp_pumped = (qp_pump(), 0);	/* qp: Windows messages (the keyboard) and the 2D screen */', 1),
    ('BIOS/KEY.C', 'int key_peekkey()\n{', 'int key_peekkey()\n{\n\tint qp_pumped = (qp_pump(), 0);	/* qp: Windows messages (the keyboard) and the 2D screen */', 1),
    ('BIOS/KEY.C', 'int key_getch()\n{', 'int key_getch()\n{\n\tint qp_pumped = (qp_pump(), 0);	/* qp: Windows messages (the keyboard) and the 2D screen */', 1),
    ('BIOS/KEY.C', 'scancode = inp( 0x60 );', 'scancode = qp_sc;	/* qp: fed by the input layer */', 1),
    ('BIOS/KEY.C', '*(ushort *)0x41a=*(ushort *)0x41c;', '/* qp: no BIOS keyboard buffer */', 2),
    ('BIOS/KEY.C', '*(ubyte *)0x417 = 0;', '', 1),
    ('BIOS/KEY.C', '*(ubyte *)0x418 = 0;', '', 1),
    ('BIOS/KEY.C', 'key_data.prev_int_9 = _dos_getvect( 9 );', '/* qp: no vector hook */', 1),
    ('BIOS/KEY.C', '_dos_setvect( 9, key_handler );', '', 1),
    ('BIOS/KEY.C', '_dos_setvect( 9, key_data.prev_int_9 );', '', 1),
    # JWasm vs MASM: the MASM 5 idiom `size TYPE[reg]` means [reg + size TYPE] (same encoding). As d1bench.
    ('3D/ROD.ASM', 'lea	ebp,size g3s_point[eax]', 'lea	ebp,[eax + size g3s_point]', 1),
    # COFF has no segment groups; in the flat model DGROUP changes no encoding
    ('2D/LINEAR.ASM', 'DGROUP  GROUP _DATA', '; qp: DGROUP GROUP _DATA (no groups in COFF; flat model)', 1),
    # GAMESEQ.C declares and uses it as void (a newmenu callback, returns nothing); NETWORK.H said int.
    # Same fix as d1bench.
    ('LIB/NETWORK.H', 'int network_endlevel_poll2(', 'void network_endlevel_poll2(', 1),
    ('MAIN/NETWORK.H', 'int network_endlevel_poll2(', 'void network_endlevel_poll2(', 1),
    # ---- -qpendlevel (src/d1/qpexit.c): level 1 at once, then the end-level sequence (timing the exit scene) ----
    ('MAIN/INFERNO.C', 'if (qp_view_main()) exit(0);', 'if (qp_view_main()) exit(0);\n\tif (qp_endlevel_test()) StartNewGame(1);\t/* qp */', 1),
    ('MAIN/GAME.C', '\tstatic int desc_dead_countdown=100;   /*  used if player shouldn\'t be playing */\n', '\tstatic int desc_dead_countdown=100;   /*  used if player shouldn\'t be playing */\n\tqp_endlevel_tick();\t/* qp: -qpendlevel */\n\tqp_mark(0);\t/* qp: frame split */\n', 1),
    ('MAIN/GAME.C', '\t\tif (RenderFlag) {\n\t\t\tif (force_cockpit_redraw) {', '\t\tqp_mark(1);\t/* qp */\n\t\tif (RenderFlag) {\n\t\t\tif (force_cockpit_redraw) {', 1),
    ('MAIN/GAME.C', '\t\t\tgame_render_frame();\n', '\t\t\tgame_render_frame();\n\t\t\tqp_mark(2);\t/* qp */\n', 1),
    ('MAIN/GAME.C', '\t\tdigi_sync_sounds();\n', '\t\tqp_mark(3);\t/* qp */\n\t\tdigi_sync_sounds();\n\t\tqp_mark(4);\t/* qp */\n', 1),
    ('MAIN/GAMESEQ.C', '\tif (!(Game_mode & GM_MULTI)) {\n\t\tdo_briefing_screens(level_num);', '\tif (!(Game_mode & GM_MULTI) && !qp_endlevel_test()) {\t/* qp: no briefing for -qpendlevel */\n\t\tdo_briefing_screens(level_num);', 1),
    # ---- the end-level terrain as curved patches (src/d1/qpterr.c) ----
    ('MAIN/TERRAIN.C', 'void render_mine(int start_seg_num,fix eye_offset);', 'void render_mine(int start_seg_num,fix eye_offset);\nint qp_terrain(vms_vector *org_point, int org_2dx, int org_2dy);\t/* qp: qpterr.c */', 1),
    ('MAIN/TERRAIN.C', '\tmine_tiles_drawn = 0;\t//clear flags', 'if (qp_terrain(org_point, org_2dx, org_2dy)) { build_light_table(); return; }\t/* qp */\n\tmine_tiles_drawn = 0;\t//clear flags', 1),
    # ---- control types: keyboard only, joystick, mouse; a new pilot's mouse bound at once (Parallax bug) ----
    ('MAIN/JOYDEFS.C', 'void joydef_menuset_1(int nitems, newmenu_item * items, int *last_key, int citem )\n', '/* qp: the control types this port has (Win95: keyboard, a DirectInput joystick, the mouse); older pilots\n   with a Flightstick / FCS / Gamepad show as Joystick, a Cyberman as Mouse */\n#define QP_NCTRL 3\nstatic int qp_ctrl_type[QP_NCTRL] = { CONTROL_NONE, CONTROL_JOYSTICK, CONTROL_MOUSE };\nstatic int qp_ctrl_index(int t) { return t == CONTROL_NONE ? 0 : (t == CONTROL_MOUSE || t == CONTROL_CYBERMAN) ? 2 : 1; }\n\nvoid joydef_menuset_1(int nitems, newmenu_item * items, int *last_key, int citem )\n', 1),
    ('MAIN/JOYDEFS.C', '\tfor (i=0; i<CONTROL_MAX_TYPES; i++ )\n\t\tif (items[i].value) Config_control_type = i;\n', '\tfor (i=0; i<QP_NCTRL; i++ )\t/* qp */\n\t\tif (items[i].value) Config_control_type = qp_ctrl_type[i];\n', 1),
    ('MAIN/JOYDEFS.C', '\t\tnitems = 10;\n\t\tm[0].type = NM_TYPE_RADIO; m[0].text = CONTROL_TEXT(0); m[0].value = 0; m[0].group = 0;\n\t\tm[1].type = NM_TYPE_RADIO; m[1].text = CONTROL_TEXT(1); m[1].value = 0; m[1].group = 0;\n\t\tm[2].type = NM_TYPE_RADIO; m[2].text = CONTROL_TEXT(2); m[2].value = 0; m[2].group = 0;\n\t\tm[3].type = NM_TYPE_RADIO; m[3].text = CONTROL_TEXT(3); m[3].value = 0; m[3].group = 0;\n\t\tm[4].type = NM_TYPE_RADIO; m[4].text = CONTROL_TEXT(4); m[4].value = 0; m[4].group = 0;\n\t\tm[5].type = NM_TYPE_RADIO; m[5].text = CONTROL_TEXT(5); m[5].value = 0; m[5].group = 0;\n\t\tm[6].type = NM_TYPE_RADIO; m[6].text = CONTROL_TEXT(6); m[6].value = 0; m[6].group = 0;\n\t\tm[7].type = NM_TYPE_MENU; m[7].text=TXT_CUST_ABOVE;\n\t\tm[8].type = NM_TYPE_TEXT; m[8].text="";\n\t\tm[9].type = NM_TYPE_MENU; m[9].text=TXT_CUST_KEYBOARD;\n', '\t\tnitems = 6;\t/* qp: keyboard only, joystick, mouse */\n\t\tfor (i=0; i<QP_NCTRL; i++ )\t{ m[i].type = NM_TYPE_RADIO; m[i].text = CONTROL_TEXT(qp_ctrl_type[i]); m[i].value = 0; m[i].group = 0; }\n\t\tm[3].type = NM_TYPE_MENU; m[3].text=TXT_CUST_ABOVE;\n\t\tm[4].type = NM_TYPE_TEXT; m[4].text="";\n\t\tm[5].type = NM_TYPE_MENU; m[5].text=TXT_CUST_KEYBOARD;\n', 1),
    ('MAIN/JOYDEFS.C', 'm[10]', 'm[6]', 4),
    ('MAIN/JOYDEFS.C', '\t\tm[Config_control_type].value = 1;\n', '\t\tm[qp_ctrl_index(Config_control_type)].value = 1;\t/* qp */\n', 1),
    ('MAIN/JOYDEFS.C', '\tint i1=9;\n', '\tint i1=5;\t/* qp */\n', 1),
    ('MAIN/JOYDEFS.C', '\t\tcase 7: {\n', '\t\tcase 3: {\t/* qp: customize above */\n', 1),
    ('MAIN/JOYDEFS.C', '\t\tcase 9: \n', '\t\tcase 5: \t/* qp: customize keyboard */\n', 1),
    ('MAIN/PLAYSAVE.C', '\tfor (i=0; i<CONTROL_MAX_TYPES; i++ )\t{\n\t\tm[i].type = NM_TYPE_MENU; m[i].text = CONTROL_TEXT(i);\n\t}\n\tm[0].text = TXT_CONTROL_KEYBOARD;\n\n\tcontrol_choice = Config_control_type;\t\t\t\t// Assume keyboard\n\n\tcontrol_choice = newmenu_do1( NULL, TXT_CHOOSE_INPUT, CONTROL_MAX_TYPES, m, NULL, control_choice );\n\n\tif ( control_choice < 0 )\n\t\treturn 0;\n\n\tfor (i=0;i<CONTROL_MAX_TYPES; i++ )\n\t\tfor (j=0;j<MAX_CONTROLS; j++ )\n\t\t\tkconfig_settings[i][j] = default_kconfig_settings[i][j];\n\tkc_set_controls();\n\n\tConfig_control_type = control_choice;\n', "\t{\t/* qp: keyboard only, joystick, mouse (the types this port has) */\n\t\tstatic int qp_t[3] = { CONTROL_NONE, CONTROL_JOYSTICK, CONTROL_MOUSE };\n\t\tfor (i=0; i<3; i++ )\t{ m[i].type = NM_TYPE_MENU; m[i].text = CONTROL_TEXT(qp_t[i]); }\n\t\tm[0].text = TXT_CONTROL_KEYBOARD;\n\t\tcontrol_choice = Config_control_type == CONTROL_NONE ? 0 : (Config_control_type == CONTROL_MOUSE || Config_control_type == CONTROL_CYBERMAN) ? 2 : 1;\n\t\tcontrol_choice = newmenu_do1( NULL, TXT_CHOOSE_INPUT, 3, m, NULL, control_choice );\n\t\tif ( control_choice < 0 )\n\t\t\treturn 0;\n\t\tcontrol_choice = qp_t[control_choice];\n\t}\n\n\tfor (i=0;i<CONTROL_MAX_TYPES; i++ )\n\t\tfor (j=0;j<MAX_CONTROLS; j++ )\n\t\t\tkconfig_settings[i][j] = default_kconfig_settings[i][j];\n\tConfig_control_type = control_choice;\t/* qp: set before kc_set_controls (Parallax set it after, so a new pilot's\n\t\t\t\t\t\t   mouse or joystick stayed unbound until Controls / customize above ran kc_set_controls again) */\n\tkc_set_controls();\n", 1),
    # ---- portal clears drawn on the NV1 before the walls (into the canvas they lay over the 3D) ----
    ('MAIN/RENDER.C', 'gr_rect(render_windows[i].left, render_windows[i].top, render_windows[i].right, render_windows[i].bot);', '{ void qp_portal_clear(int l, int t, int r, int b); qp_portal_clear(render_windows[i].left, render_windows[i].top, render_windows[i].right, render_windows[i].bot); }\t/* qp: on the NV1 under the walls, not over them in the 2D layer */', 1),
    # GAME.C init_cockpit: the cockpits' gr_ibitblt copies the render buffer onto the hole at its top left
    # (minx, miny), not at the sub-buffer's 0,0. The NV1 draws the 3D where it lands (qpface.c
    # qp_cockpit_hole); the rear view cockpit's hole is lower down. Other modes: no hole (0, 0).
    ('MAIN/GAME.C', '\tif ( VR_render_mode != VR_NONE )\n\t\tCockpit_mode = CM_FULL_SCREEN;\n',
     '\tqp_cockpit_hole(0, 0);\t/* qp: no ibitblt hole unless a cockpit below */\n\tif ( VR_render_mode != VR_NONE )\n\t\tCockpit_mode = CM_FULL_SCREEN;\n', 1),
    ('MAIN/GAME.C', '\t\tgame_init_render_sub_buffers( 0, 0, maxx-minx+1, maxy-miny+1 );\n',
     '\t\tgame_init_render_sub_buffers( 0, 0, maxx-minx+1, maxy-miny+1 );\n\t\tqp_cockpit_hole(minx, miny);\t/* qp: where gr_ibitblt puts the 3D */\n', 1),
    # GAME.C show_boxed_message ("Prepare for Descent..." while a level loads, "Pause", ...): DOS drew it
    # on the VGA screen, so it showed at once; a level load never waits for a key, so it never reached the
    # NV1. qp_show_now (qpnv.c) presents the 2D screen as soon as the box is drawn.
    ('MAIN/GAME.C', '\tgr_ustring( 0x8000, y, msg );\n\n}', '\tgr_ustring( 0x8000, y, msg );\n\tqp_show_now();\t/* qp: on screen at once, as on DOS */\n\n}', 1),
    # STATE.C save thumbnails: render_frame(0) draws on the NV1, not into the 100x50 canvas, so saves got
    # black squares with junk. The view is taken from the screen as the save menu opens (qp_thumb_grab,
    # time already stopped) and copied into the canvas after render_frame(0), which still runs (it marks
    # segments visited for the automap); its NV1 work is dropped (qpnv.c qp_thumb_put).
    ('MAIN/STATE.C', '\tstop_time();\n\n\tif (!state_get_save_file(filename,desc,0))',
     '\tstop_time();\n\tqp_thumb_grab();\t/* qp: the view for the thumbnail, before the menu covers it */\n\n\tif (!state_get_save_file(filename,desc,0))', 1),
    ('MAIN/STATE.C', '\t\t\trender_frame(0);\n\t\t}\n\t\tfwrite( cnv->cv_bitmap.bm_data',
     '\t\t\trender_frame(0);\n\t\t\tqp_thumb_put(cnv->cv_bitmap.bm_data);\t/* qp: the picture (render_frame drew on the NV1) */\n\t\t}\n\t\tfwrite( cnv->cv_bitmap.bm_data', 1),
    # 2D/CANVAS.C gr_show_canvas: on DOS it moved the display start (mode X / VESA page flip) and did
    # nothing for linear screens. Every screen is linear here, so the canvas shown is noted for the
    # presenter (qpplat.c qp_show_screen): the automap's two 320x400 pages (rows 0 and 401) flip again.
    ('2D/CANVAS.C', '\t\tgr_vesa_setstart( canv->cv_bitmap.bm_x, canv->cv_bitmap.bm_y );\n',
     '\t\tgr_vesa_setstart( canv->cv_bitmap.bm_x, canv->cv_bitmap.bm_y );\n\telse\n\t\tqp_show_screen( canv->cv_bitmap.bm_data );\t/* qp: the page on show */\n', 1),
]

RLE_DECODE_C = '''int gr_rle_decode_asm( ubyte * src, ubyte * dest )
{
	for (;;) {
		ubyte b = *src++;
		if ((b & 0xE0) != 0xE0) { *dest++ = b; continue; }
		b &= 31;
		if (!b) break;
		{ ubyte c = *src++; while (b--) *dest++ = c; }
	}
	return (int)dest;
}'''

def digi_restore(m):
    """MAIN/DIGI.C after its includes: the released source has the HMI SOS code commented out
    ("-KRB", 1998: the library could not be published). Restore Parallax's code as it was: drop the
    bare /* and */ lines that wrap it and the stand-in `return ...;//KRB` lines, un-comment the two
    one-line link wrappers, and give digi_start_sound back its original signature (kept in a comment).
    The HMI calls then go to src/d1/qpsos.h + qpsound.c (DirectSound)."""
    import re as _re
    t = m.group(0)
    t = _re.sub(r'^[ \t]*(?:/\*|\*/)[ \t]*\n', '', t, flags=_re.M)
    t = _re.sub(r'^[ \t]*return[^;\n]*;[ \t]*//[^\n]*KRB[^\n]*\n', '', t, flags=_re.M | _re.I)
    t = t.replace('\tdigi_total_locks=digi_total_locks;//blah -KRB\n', '')
    t = t.replace('\t//return digi_link_sound_to_object2(', '\treturn digi_link_sound_to_object2(')
    t = t.replace('\t//return digi_link_sound_to_pos2(', '\treturn digi_link_sound_to_pos2(')
    t = t.replace('WORD digi_start_sound(void * sampledata, short soundnum )',
                  'WORD digi_start_sound(_SOS_START_SAMPLE * sampledata, short soundnum )	/* qp: the original (above) */')
    t = t.replace('\tif ( (digi_midi_type<1) && (digi_driver_board<1) )',
                  '\tqp_sound_config();	/* qp: DirectSound is the board (src/d1/qpsound.c) */\n\tif ( (digi_midi_type<1) && (digi_driver_board<1) )')
    return t


REGEX = [
    # ---- sound: Parallax's DIGI.C restored over the SOS stand-in (src/d1/qpsos.h, qpsound.c) ----
    ('MAIN/DIGI.C', r'(?<=#include "kconfig.h")\n.*\Z', digi_restore, 1),
    # ---- 2D layer (src/d1/qpover.c): the 3D canvas starts as transparent (255) each frame, so the
    # finished 320x200 screen tells the overlay which pixels are cockpit / HUD and which are 3D
    ('MAIN/GAME.C', r'(\tif \( Game_double_buffer \)\s*\n\t\tgr_set_current_canvas\(&VR_render_sub_buffer\[0\]\);\n\telse\t\{\n\t\tgr_set_current_canvas\(&Screen_3d_window\);\n\t\}\n\n)(\trender_frame\(0\);)',
     r'\1\tqp_render_canvas_key();	/* qp */\n\2', 1),
    # ---- timedemo (src/d1/qptdemo.c): -timedemo FILE plays FILE from start-up, one recorded frame per
    # rendered frame (playback style pinned to NORMAL: no interpolating or skipping), FrameTime =
    # the recorded frame time, and reports raw frame counts and times at the end of the demo.
    ('MAIN/INFERNO.C', r'if \(Auto_demo\)\s*\{\s*newdemo_start_playback\("DESCENT.DEM"\);',
     'if (qp_timedemo_name()) {	/* qp: timedemo */\n\t\tnewdemo_start_playback(qp_timedemo_name());\n'
     '\t\tif (Newdemo_state == ND_STATE_PLAYBACK) Function_mode = FMODE_GAME;\n\t} else if (Auto_demo)\t{\n'
     '\t\tnewdemo_start_playback("DESCENT.DEM");', 1),
    ('MAIN/INFERNO.C', r'if \(!Auto_demo\) \t\{\n\t\tkey_flush\(\);\n\t\tRegisterPlayer\(\);',
     'if (!Auto_demo && !qp_timedemo_name() && !FindArg("-qpview") && !FindArg("-qpendlevel")) \t{	/* qp: no pilot prompt when timing or viewing models, as for -autodemo */\n\t\tkey_flush();\n\t\tRegisterPlayer();', 1),
    ('MAIN/NEWDEMO.C', r'if \(\(playback_style == NORMAL_PLAYBACK\) && \(NewdemoFrameCount > 10\)\)',
     'if (!qp_timedemo_on && (playback_style == NORMAL_PLAYBACK) && (NewdemoFrameCount > 10))	/* qp */', 2),
    ('MAIN/NEWDEMO.C', r'^(void newdemo_stop_playback\(\)\s*\{)', r'\1\n\tqp_timedemo_end();	/* qp: report and exit when timing */', 1),
    ('MAIN/GAME.C', r'(\tlast_timer_value = timer_value;\n)', r'\1\tqp_nv_frame();	/* qp: the NV1 frame boundary, every game frame */\n\tif (qp_timedemo_on) FrameTime = qp_timedemo_frametime();	/* qp */\n', 1),
    # ---- renderer bridge (src/d1/qpface.c): render_face hands the whole face (after Parallax's own
    # backface test and lighting) to the NV1 patch path instead of the clipper + scanline mapper.
    # slot: 0 = quad, 1 = the side's first triangle (uvls / uvls+1), 2 = its second (temp_uvls).
    ('MAIN/RENDER.C', r'^(\t\tg3_draw_tmap\(nv,pointlist,\(g3s_uvl \*\) uvl_copy,bm\);)',
     '\tif (!qp_face(segnum, sidenum, nv == 4 ? 0 : (uvlp >= Segments[segnum].sides[sidenum].uvls && uvlp < Segments[segnum].sides[sidenum].uvls + 4) ? 1 : 2,\n'
     '\t\t\tnv, pointlist, (g3s_uvl *) uvlp, (g3s_uvl *) uvl_copy, tmap1, tmap2, bm))	/* qp: NV1 patches */\n\\1', 1),
    # ---- disk reads during play, counted (timedemo report): PIGGY.C reading a bitmap from DESCENT.PIG
    ('MAIN/PIGGY.C', r'(\t\tstop_time\(\);\n\n\tReDoIt:)', '\t\tqp_page_in(i);	/* qp: count it */\n\\1', 1),
    # ---- 2D/GR.C: canvas and mode logic kept; the screen of every mode becomes a linear memory
    # buffer (qp_screen_buffer, presented through the NV1); VGA/BIOS probing and the BIOS data area
    # (text mode save/restore, cursor) go.
    ('2D/GR.C', r'^(int isvga\(\)\s*)\{.*?^\}', r'\1{ return 1; }	/* qp: Win95 machine */', 1),
    ('2D/GR.C', r'^(int gr_mode13_checkmode\(\)\s*)\{.*?^\}', r'\1{ return 0; }	/* qp */', 1),
    ('2D/GR.C', r'^(int gr_save_mode\(\)\s*)\{.*?^\}', r'\1{ return 0; }	/* qp: no text screen to save */', 1),
    ('2D/GR.C', r'^(void gr_restore_mode\(\)\s*)\{.*?^\}', r'\1{ }	/* qp */', 1),
    ('2D/GR.C', r'^(ubyte is_graphics_mode\(\)\s*)\{.*?^\}', r'\1{ return 1; }	/* qp */', 1),
    ('2D/GR.C', r'^(void gr_setcursor\(ubyte x, ubyte y, ubyte sline, ubyte eline\)\s*)\{.*?^\}', r'\1{ }	/* qp */', 1),
    ('2D/GR.C', r'^(void gr_getcursor\(ubyte \*x, ubyte \*y, ubyte \* sline, ubyte \* eline\)\s*)\{.*?^\}',
     r'\1{ *x = *y = *sline = *eline = 0; }	/* qp */', 1),
    ('2D/GR.C', r'data = 0xA0000;', 'data = (unsigned)qp_screen_buffer(w, h);	/* qp */', 3),
    ('2D/GR.C', r't=BM_SVGA; data = 0;', 't=BM_LINEAR; data = (unsigned)qp_screen_buffer(w, h);	/* qp */', None),
    ('2D/GR.C', r'r = w / 4;t = BM_MODEX; data = 0;', 'r = w; t = BM_LINEAR; data = (unsigned)qp_screen_buffer(w, h);	/* qp */', 1),
    # BIOS/KEY.C: the handler's name (lock_region size calc included) -> key_handler_qp, and drop the
    # keyboard controller / PIC acknowledge at its end
    ('BIOS/KEY.C', r'\bkey_handler\b', 'key_handler_qp', None),
    ('BIOS/KEY.C', r'\ttemp = inp\(0x61\);.*?outp\( 0x20, 0x20 \);[^\n]*', '\t/* qp: no keyboard controller / PIC acknowledge */', 1),
    # Watcom inline asm (#pragma aux) for the bitmap RLE decoder. VC6 cannot take Watcom pragma
    # bodies; this is the same algorithm in C: a byte with the top 3 bits set (0xE0) is a run of
    # (byte & 31) copies of the next byte, count 0 ends the stream, any other byte is a literal.
    # The asm returned the end pointer (value [edi]); its only caller ignores it.
    ('2D/RLE.C', r'^int gr_rle_decode_asm\( ubyte \* src, ubyte \* dest \);\s*\n#pragma aux gr_rle_decode_asm.*?"done:[^"]*";',
     RLE_DECODE_C.replace('\\', '\\\\'), 1),
    # rep stosb
    ('2D/RLE.C', r'^void rle_stosb\(char \*dest, int len, int color\);\s*\n#pragma aux rle_stosb[^\n]*\n',
     'void rle_stosb(char *dest, int len, int color) { memset(dest, color, len); }\n', 1),
]

VOID_FUNCS = [
    ('2D/BITBLT.C', 'gr_ubitmap'),
    ('2D/BITBLT.C', 'gr_ubitmapm'),
    ('2D/BITBLT.C', 'gr_bitmap'),
    ('2D/BITBLT.C', 'gr_bitmapm'),
    ('2D/BITBLT.C', 'gr_bm_ubitblt00_rle'),
    ('2D/BITBLT.C', 'gr_bm_ubitblt00m_rle'),
    ('2D/BITBLT.C', 'gr_bm_ubitblt0x_rle'),
    ('2D/BITMAP.C', 'build_colormap_good'),
    ('2D/BOX.C', 'gr_ubox'),
    ('2D/BOX.C', 'gr_box'),
    ('2D/CANVAS.C', 'gr_init_canvas'),
    ('2D/CANVAS.C', 'gr_init_sub_canvas'),
    ('2D/CANVAS.C', 'gr_free_canvas'),
    ('2D/CANVAS.C', 'gr_free_sub_canvas'),
    ('2D/CANVAS.C', 'gr_clear_canvas'),
    ('2D/PALETTE.C', 'gr_palette_load'),
    ('2D/PIXEL.C', 'gr_upixel'),
    ('2D/PIXEL.C', 'gr_pixel'),
    ('2D/RECT.C', 'gr_urect'),
    ('2D/RECT.C', 'gr_rect'),
    ('2D/RLE.C', 'rle_expand_texture_sub'),
    ('2D/SCALE.C', 'scale_bitmap_asm'),
    ('2D/SCALE.C', 'scale_bitmap_asm_rle'),
    ('2D/SCALE.C', 'scale_bitmap_cc_asm'),
    ('2D/SCALE.C', 'scale_bitmap_cc_asm_rle'),
    ('MAIN/AI.C', 'init_boss_segments'),
    ('MAIN/AI.C', 'ai_multi_send_robot_position'),
    ('MAIN/AIPATH.C', 'ai_path_set_orient_and_vel'),
    ('MAIN/AIPATH.C', 'maybe_ai_path_garbage_collect'),
    ('MAIN/AUTOMAP.C', 'adjust_segment_limit'),
    ('MAIN/AUTOMAP.C', 'draw_all_edges'),
    ('MAIN/AUTOMAP.C', 'automap_build_edge_list'),
    ('MAIN/GAME.C', 'game_init_render_sub_buffers'),
    ('MAIN/GAME.C', 'draw_centered_text'),
    ('MAIN/GAME.C', 'GameLoop'),
    ('MAIN/GAME.C', 'powerup_grab_cheat_all'),
    ('MAIN/GAMESEQ.C', 'init_player_stats_game'),
    ('MAIN/GAMESEQ.C', 'init_player_stats_level'),
    ('MAIN/GAMESEQ.C', 'init_player_stats_new_ship'),
    ('MAIN/GAMESEQ.C', 'copy_defaults_to_robot_all'),
    ('MAIN/INFERNO.C', 'check_joystick_calibration'),
    ('MAIN/INFERNO.C', 'show_order_form'),
    ('MAIN/KCONFIG.C', 'kc_drawitem'),
    ('MAIN/KCONFIG.C', 'kc_change_key'),
    ('MAIN/KCONFIG.C', 'kc_change_joybutton'),
    ('MAIN/KCONFIG.C', 'kc_change_mousebutton'),
    ('MAIN/KCONFIG.C', 'kc_change_joyaxis'),
    ('MAIN/KCONFIG.C', 'kc_change_mouseaxis'),
    ('MAIN/KCONFIG.C', 'kc_change_invert'),
    ('MAIN/KCONFIG.C', 'kconfig_read_fcs'),
    ('MAIN/KCONFIG.C', 'kconfig_set_fcs_button'),
    ('MAIN/MENU.C', 'do_option'),
    ('MAIN/MENU.C', 'do_detail_level_menu_custom'),
    ('MAIN/MENU.C', 'do_multi_player_menu'),
    ('MAIN/MODEM.C', 'com_send_choice'),
    ('MAIN/MODEM.C', 'add_phone_number'),
    ('MAIN/MODEM.C', 'serial_link_start'),
    ('MAIN/MODEM.C', 'serial_sync_abort'),
    ('MAIN/MODEM.C', 'com_process_sync'),
    ('MAIN/MULTI.C', 'multi_reset_player_object'),
    ('MAIN/MULTI.C', 'multi_set_robot_ai'),
    ('MAIN/MULTI.C', 'multi_save_game'),
    ('MAIN/MULTI.C', 'multi_restore_game'),
    ('MAIN/MULTI.C', 'extract_netplayer_stats'),
    ('MAIN/MULTIBOT.C', 'multi_delete_controlled_robot'),
    ('MAIN/MULTIBOT.C', 'multi_send_release_robot'),
    ('MAIN/MULTIBOT.C', 'multi_send_robot_position_sub'),
    ('MAIN/OBJECT.C', 'obj_detach_one'),
    ('MAIN/OBJECT.C', 'obj_detach_all'),
    ('MAIN/RENDER.C', 'render_mine'),
    ('MAIN/SCORES.C', 'scores_view'),
    ('MAIN/TEXMERGE.C', 'merge_textures_new'),
    ('MAIN/TEXMERGE.C', 'merge_textures_super_xparent'),
    ('MAIN/TITLES.C', 'title_save_game'),
    ('MAIN/WALL.C', 'kill_stuck_objects'),
    ('MAIN/DIGI.C', 'digi_set_max_channels'),
    ('MAIN/NETWORK.C', 'network_send_objects'),
    ('MAIN/NETWORK.C', 'network_send_rejoin_sync'),
    ('MAIN/NETWORK.C', 'network_dump_player'),
    ('MAIN/NETWORK.C', 'network_update_netgame'),
    ('MAIN/NETWORK.C', 'network_send_endlevel_sub'),
    ('MAIN/NETWORK.C', 'network_send_game_info'),
    ('MAIN/NETWORK.C', 'network_read_endlevel_packet'),
    ('MAIN/NETWORK.C', 'network_read_object_packet'),
    ('MAIN/NETWORK.C', 'network_read_sync_packet'),
    ('MAIN/NETWORK.C', 'network_flush'),
    ('MAIN/NETWORK.C', 'network_listen'),
    ('MAIN/NETWORK.C', 'network_read_pdata_packet'),
]
