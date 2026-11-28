"""Parallax's Watcom asm modules, unchanged, for the VC6 build: the fixed-point/vector maths
(FIX.ASM, VECMAT.ASM) and the 3D library (3D/*.ASM: transforms, projection, clipping, polygon
models). The 3D lib stays Parallax's because gameplay reads its results: RENDER.C's traversal fills
Ordered_rendered_object_list (homing targets, LASER.C) and Automap_visited from its clip codes.

Each module's asm is assembled by JWasm as Parallax wrote it, except for names:
  * every routine the modules export is renamed X -> _wc_X (C can't name Watcom's bare symbols);
  * every Watcom-convention C function the asm calls (OUTWARD) is renamed f_ -> _wcx_f, and a naked
    thunk wcx_f takes the register arguments, calls the VC6 function cdecl, and preserves every
    register but EAX (Watcom code may rely on any of them surviving).
For each `#pragma aux NAME "sym" parm [r1] [r2] ... value [rv]` in the module headers (the non-INLINE
declarations, the ones the shipped game used) a naked wrapper loads the registers exactly as the
pragma says, calls the original code and returns the value register in EAX, preserving
EBX/ESI/EDI/EBP for VC6. The pragma-bodied inline routines (fixmul, fixdiv, fixmuldiv, vm_vec_make,
vm_angvec_make) are in src/d1/d1inline.c, instruction for instruction.
The maths is verified bit-exact against Open Watcom by tools/mathtest.py.

  build(src, gen_dir, env, jwasm, modules=('math',)) -> (obj paths, generated .c path, pragmas)
"""
import os, re, subprocess

MODULES = {
    'math': dict(asm=['FIX/FIX.ASM', 'VECMAT/VECMAT.ASM'], incs=['LIB/FIX.INC', 'LIB/VECMAT.INC'],
                 hdrs=['LIB/FIX.H', 'LIB/VECMAT.H'], extra=['fix_sincos_', 'fix_fastsincos_']),
    # the 3D makefile's object list (OBJECTS.ASM is not in it)
    '3d': dict(asm=['3D/' + n + '.ASM' for n in ['CLIPPER', 'DRAW', 'GLOBVARS', 'HORIZON', 'INSTANCE', 'INTERP',
                                                'MATRIX', 'POINTS', 'ROD', 'SETUP']],
               incs=['3D/3D.INC'], hdrs=['LIB/3D.H'], extra=[]),
    # 2D memory-only asm (linear canvases). No pragmas: Watcom's default convention (EAX, EDX, EBX,
    # ECX; none takes more than four). Exports are their PUBLIC routines (names ending in _).
    # MODEX.ASM / VESA.ASM drive DOS video hardware and are stubbed (src/d1/qp2d.c).
    '2d': dict(asm=['2D/LINEAR.ASM', '2D/LBITBLT.ASM', '2D/SCALEA.ASM'], incs=[], hdrs=[], extra=[], publics=True),
}
SAVED = ['ebx', 'esi', 'edi', 'ebp']	# VC6 callee-saved
# assembled out in VECMAT.ASM (AVG4_ENABLED = V2MN_ENABLED = 0): never in the shipped game, so no
# public and no wrapper (a caller would have failed to link then too)
DISABLED = ['vm_vec_avg4', 'vm_vector_2_matrix_norm']
# wrappers written by hand below (function pointers cross the boundary)
SPECIAL = ['g3_set_special_render']
# routines replaced by C (src/d1/qpinterp.c): their wrappers get these names instead, so the C version
# takes the Parallax name and can still call the original (-nvinterpasm)
C_OVERRIDE = {'g3_draw_polygon_model': 'qp_asm_draw_polygon_model', 'g3_set_interp_points': 'qp_asm_set_interp_points'}
# asm data the C side reads: a public label added before the definition (the asm is unchanged)
DATA_LABELS = {'3D/GLOBVARS.ASM': [('View_matrix', 'vms_matrix')]}
# Watcom C functions the 3D asm calls: name_ -> (VC6 C function, register argument count).
# Watcom's default convention passes up to four in EAX, EDX, EBX, ECX; none of these takes more.
OUTWARD = {
    'gr_setcolor_': ('gr_setcolor', 1),
    'gr_upoly_tmap_': ('gr_upoly_tmap', 2),
    'gr_line_': ('gr_line', 4),
    'draw_tmap_': ('draw_tmap', 3),
    'scale_bitmap_': ('qp_sprite', 2),	# sprites on the NV1 (src/d1/qpover.c); scale_bitmap when the NV1 is off
    'gr_disk_': ('gr_disk', 3),
    'gr_clear_canvas_': ('gr_clear_canvas', 1),
    'gr_find_closest_color_15bpp_': ('gr_find_closest_color_15bpp', 1),
    'init_interface_vars_to_assembler_': ('init_interface_vars_to_assembler', 0),
    'div0_init_': ('div0_init', 1),
    'atexit_': ('qp_wc_atexit', 1),	# registers g3_close (asm) for exit: see qpcompat.c
}
REGS = ['eax', 'edx', 'ebx', 'ecx']


def exported(src, mod):
    """routines a module exports: every `extn` in its .INC files plus its extras"""
    names = []
    for inc in MODULES[mod]['incs']:
        for line in open(os.path.join(src, inc), encoding='latin-1'):
            m = re.match(r'\s*extn\s+(.*)', line)
            if m:
                names += [n for n in re.split(r'[\s,]+', m.group(1).split(';')[0]) if n]
    if MODULES[mod].get('publics'):
        for f in MODULES[mod]['asm']:
            for line in open(os.path.join(src, f), encoding='latin-1'):
                m = re.match(r'\s*public\s+(.*)', line, re.I)
                if m:
                    names += [n for n in re.split(r'[\s,]+', m.group(1).split(';')[0]) if n.endswith('_')]
                    names = [n[4:] if n.startswith('_wc_') else n for n in names]
    return list(dict.fromkeys(names + MODULES[mod]['extra']))


def rename_asm(src, mods, names):
    rx = re.compile(r'\b(' + '|'.join(re.escape(n) for n in sorted(names, key=len, reverse=True)) + r')\b')
    ox = re.compile(r'\b(' + '|'.join(re.escape(n) for n in OUTWARD) + r')(?=\W)')
    for mod in mods:
        for f in MODULES[mod]['asm'] + MODULES[mod]['incs']:
            p = os.path.join(src, f)
            s = open(p, encoding='latin-1', newline='').read()
            if ';qp: renamed' in s:
                continue	# already done (--keep)
            s = rx.sub(r'_wc_\1', s)
            s = ox.sub(lambda m: '_wcx_' + m.group(1)[:-1], s)
            nl = '\r\n' if '\r\n' in s else '\n'
            if f.upper().endswith('.ASM'):
                # externdef + a `name:` label is public in JWasm's OMF output but not its COFF output:
                # say so explicitly for the routines this file defines (visibility only, no code change)
                defined = [n for n in names if n not in DISABLED and
                           re.search(r'^_wc_' + re.escape(n) + r'(:|\s+proc\b|\s+label\b)', s, re.M | re.I)]
                m = list(re.finditer(r'^\s*end\s*$', s, re.M | re.I))
                at = m[-1].start() if m else len(s)
                s = s[:at] + ''.join('\tpublic\t_wc_%s%s' % (n, nl) for n in defined) + s[at:]
                # outward names declared in shared includes (GR.INC) that stay untouched: declare
                # the renamed ones here, after the includes (externdef may repeat harmlessly)
                used = sorted(set(re.findall(r'\b_wcx_\w+', s)))
                inc = list(re.finditer(r'^\s*include\s+\S+[^\n]*\n', s, re.M | re.I))
                if used and inc:
                    at = inc[-1].end()
                    s = s[:at] + ''.join('\texterndef\t%s:near%s' % (u, nl) for u in used) + s[at:]
            for var, typ in DATA_LABELS.get(f, []):
                rx_def = re.compile(r'^' + re.escape(var) + r'\s+' + re.escape(typ) + r'\b', re.M)
                assert len(rx_def.findall(s)) == 1, (f, var)
                s = rx_def.sub(lambda m: '\tpublic\t_qp_%s%s_qp_%s\tlabel\tbyte%s%s' % (var, nl, var, nl, m.group(0)), s)
            open(p, 'w', encoding='latin-1', newline='').write(';qp: renamed' + nl + s)


def pragmas(src, mods):
    """(c_name, asm_symbol, [arg regs], value reg or None) for the register-call routines"""
    out = []
    for mod in mods:
        for hdr in MODULES[mod]['hdrs']:
            s = open(os.path.join(src, hdr), encoding='latin-1').read().replace('\r\n', '\n')
            # drop the INLINE alternatives: the shipped build did not define INLINE
            if hdr.endswith('VECMAT.H'):
                s = re.sub(r'#else[^\n]*\n.*?#endif', '#endif', s, flags=re.S)
            for m in re.finditer(r'^#pragma aux (\w+)([^\n]*(?:\\\n[^\n]*)*)', s, re.M):
                name, rest = m.group(1), m.group(2)
                if '=' in rest:
                    continue	# has an inline body (`... = "asm"`): those are in d1inline.c
                q = re.match(r'\s*"([^"]*)"', rest)
                sym = name + '_' if not q else (name if q.group(1) == '*' else name + '_' if q.group(1) == '*_' else q.group(1))
                pm = re.search(r'parm\s+((?:\[[^\]]*\]\s*)+)', rest)
                regs = []
                if pm:
                    for grp in re.findall(r'\[([^\]]*)\]', pm.group(1)):
                        regs += grp.split()
                vm = re.search(r'value\s+\[(\w+)\]', rest)
                out.append((name, sym, regs, vm.group(1) if vm else None))
    return out


def outward_thunks():
    lines = ['/* outward: Watcom register calls from Parallax asm into VC6 C */']
    for wname, (cname, n) in sorted(OUTWARD.items()):
        lines.append('int %s();' % cname)
        lines.append('__declspec(naked) void wcx_%s(void)' % wname[:-1])
        lines.append('{')
        lines.append('\t__asm {')
        for r in ['ebx', 'ecx', 'edx', 'esi', 'edi', 'ebp']:
            lines.append('\t\tpush %s' % r)
        for r in reversed(REGS[:n]):
            lines.append('\t\tpush %s' % r)
        lines.append('\t\tcall %s' % cname)
        if n:
            lines.append('\t\tadd esp, %d' % (4 * n))
        for r in reversed(['ebx', 'ecx', 'edx', 'esi', 'edi', 'ebp']):
            lines.append('\t\tpop %s' % r)
        lines.append('\t\tret')
        lines.append('\t}')
        lines.append('}')
    return lines


# g3_set_special_render(tmap_drawer, flat_drawer, line_drawer): the asm calls these through pointers
# with Watcom register arguments, so C pointers are routed through fixed thunks (NULL = default drawer)
SPECIAL_RENDER = r'''
/* g3_set_special_render: parm [eax] [edx] [ebx]; the drawers are called draw_tmap-style
   (eax, edx, ebx), gr_upoly_tmap-style (eax, edx) and gr_line-style (eax, edx, ebx, ecx) */
static void *sr_c[3];
%THUNKS%
void wc_g3_set_special_render(void);
__declspec(naked) static void sr_call(void *t, void *f, void *l)
{
	__asm {
		push ebx
		push esi
		push edi
		push ebp
		mov eax, [esp + 20]
		mov edx, [esp + 24]
		mov ebx, [esp + 28]
		call wc_g3_set_special_render
		pop ebp
		pop edi
		pop esi
		pop ebx
		ret
	}
}
void g3_set_special_render(void *t, void *f, void *l)
{
	sr_c[0] = t; sr_c[1] = f; sr_c[2] = l;
	sr_call(t ? (void *)sr_thunk0 : 0, f ? (void *)sr_thunk1 : 0, l ? (void *)sr_thunk2 : 0);
}
'''


def defined_syms(src, mods):
    out = set()
    for mod in mods:
        for f in MODULES[mod]['asm']:
            for m in re.finditer(r'^\s*public\s+(.*)', open(os.path.join(src, f), encoding='latin-1').read(), re.M | re.I):
                out |= set(n[4:] for n in re.split(r'[\s,]+', m.group(1).split(';')[0]) if n.startswith('_wc_'))
    return out


def wrappers(prag, mods, have):
    lines = ['/* generated by tools/d1math.py from Parallax\'s #pragma aux lines: do not edit */', '']
    # pragmas whose routine is not in the built asm (OBJECTS.ASM is not in the makefile; g3_new_points
    # and g3_restore_points exist only as pragmas) get no wrapper: calling one would not have linked
    skip = DISABLED + SPECIAL + [sym for _, sym, _, _ in prag if sym not in have]
    for sym in sorted(set(sym for name, sym, _, _ in prag if sym not in skip and name not in skip)):
        lines.append('void wc_%s(void);' % sym)
    lines.append('')
    for name, sym, regs, val in prag:
        if sym in skip or name in skip:
            continue
        lines.append('/* %s: parm %s value %s -> %s */' % (name, ' '.join('[%s]' % r for r in regs), val, sym))
        lines.append('__declspec(naked) void %s(void)' % C_OVERRIDE.get(name, name))
        lines.append('{')
        lines.append('\t__asm {')
        for r in SAVED:
            lines.append('\t\tpush %s' % r)
        base = 4 + 4 * len(SAVED)	# return address + saved registers
        for i, r in enumerate(regs):
            r32 = {'ax': 'eax', 'bx': 'ebx', 'cx': 'ecx', 'dx': 'edx'}.get(r, r)
            lines.append('\t\tmov %s, [esp + %d]' % (r32, base + 4 * i))
        lines.append('\t\tcall wc_%s' % sym)
        if val in ('al', 'bl', 'cl', 'dl'):	# ubyte codes / bool
            lines.append('\t\tmovzx eax, %s' % val)
        elif val in ('ax', 'bx', 'cx', 'dx'):	# fixang is signed short; long_sqrt returns ushort
            lines.append('\t\t%s eax, %s' % ('movzx' if name == 'long_sqrt' else 'movsx', val))
        elif val and val != 'eax':
            lines.append('\t\tmov eax, %s' % val)
        for r in reversed(SAVED):
            lines.append('\t\tpop %s' % r)
        lines.append('\t\tret')
        lines.append('\t}')
        lines.append('}')
        lines.append('')
    if '3d' in mods:
        lines += outward_thunks()
        th = []
        for i in range(3):
            th += ['__declspec(naked) static void sr_thunk%d(void)' % i, '{', '	__asm {']
            th += ['		push %s' % r for r in ['ebx', 'ecx', 'edx', 'esi', 'edi', 'ebp']]
            th += ['		push %s' % r for r in reversed(REGS)]	# all four: extras are harmless to cdecl
            th += ['		mov eax, sr_c[%d]' % (4 * i), '		call eax', '		add esp, 16']
            th += ['		pop %s' % r for r in reversed(['ebx', 'ecx', 'edx', 'esi', 'edi', 'ebp'])]
            th += ['		ret', '	}', '}']
        lines.append(SPECIAL_RENDER.replace('%THUNKS%', '\n'.join(th)))
    return '\n'.join(lines)


def build(src, gen, env, jwasm, modules=('math',)):
    os.makedirs(gen, exist_ok=True)
    names = []
    for mod in MODULES:	# always rename the maths too: the 3D asm calls it
        if mod == 'math' or mod in modules:
            names += exported(src, mod)
    mods = [m for m in MODULES if m == 'math' or m in modules]
    rename_asm(src, mods, names)
    objs = []
    for mod in mods:
        for f in MODULES[mod]['asm']:
            o = os.path.join(gen, os.path.splitext(os.path.basename(f))[0].lower() + '.obj')
            p = subprocess.run([jwasm, '-q', '-coff', '-I' + os.path.join(src, 'LIB'), '-I' + os.path.join(src, 'INCLUDES'),
                                '-I' + os.path.join(src, os.path.dirname(f)), '-Fo' + o, os.path.join(src, f)],
                               capture_output=True, text=True, errors='replace')
            if p.returncode != 0 or not os.path.exists(o):
                raise SystemExit('JWasm failed on %s:\n%s' % (f, p.stdout + p.stderr))
            objs.append(o)
    prag = pragmas(src, mods)
    for mod in mods:
        if MODULES[mod].get('publics'):
            prag += [(n[:-1], n, ['eax', 'edx', 'ebx', 'ecx'], 'eax') for n in exported(src, mod)]
    wc = os.path.join(gen, 'd1mathw.c')
    open(wc, 'w').write(wrappers(prag, mods, defined_syms(src, mods)))
    return objs, wc, prag
