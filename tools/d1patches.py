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
    # GAMESEQ.C declares and uses it as void (a newmenu callback, returns nothing); NETWORK.H said int.
    # Same fix as d1bench.
    ('LIB/NETWORK.H', 'int network_endlevel_poll2(', 'void network_endlevel_poll2(', 1),
    ('MAIN/NETWORK.H', 'int network_endlevel_poll2(', 'void network_endlevel_poll2(', 1),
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

REGEX = [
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
