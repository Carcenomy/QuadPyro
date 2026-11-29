"""Descent 1.5 game code (Parallax source) under VC6: build driver for the QuadPyro port.

  python -I tools\\d1port.py [--keep] [--census]     (from the quadpyro folder)

1. Copies refs\\descent to out\\d1src (refs is never edited; fresh unless --keep), strips DOS EOF
   markers (0x1A), applies tools\\d1patches.py (every change to Parallax's code, with the reason).
2. Compiles the C files of each library's real object list (uncommented *_OBJS in its MAKEFILE, as
   d1bench does) and MAIN's game objects with VC6 cl, Watcom's ABI-relevant defaults matched:
     /Zp1  structures byte-packed (Watcom default; data files are read as whole structs)
     /J    char unsigned (Watcom default)
   Assembly files are listed, not built: their replacements are ours (maths transliterated to __asm,
   renderer/platform layers replaced).
3. Writes out\\d1port.log. --census prints per-file error counts and the commonest error codes.
"""
import os, sys, re, shutil, subprocess, collections

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
CODE = os.path.dirname(ROOT)
REF = os.path.join(CODE, 'refs', 'descent')
OUT = os.path.join(ROOT, 'out')
SRC = os.path.join(OUT, 'd1src')
OBJ = os.path.join(OUT, 'd1obj')
LOG = os.path.join(OUT, 'd1port.log')
sys.path.insert(0, HERE)
from d1patches import PATCHES, REGEX, VOID_FUNCS  # noqa: E402

DIRS = ['MISC', 'FIX', 'CFILE', '2D', 'BIOS', 'IFF', 'DIV', 'MEM', 'VECMAT', '3D', 'TEXMAP', 'MAIN']
# replaced wholesale, not compiled: BIOS -> our Win32/DirectInput platform layer (same API);
# TEXMAP -> the QuadPyro NV1 renderer (its headers stay, the game includes them). 3D is kept: its
# asm is Parallax's, built by tools/d1math.py, and only its drawing calls go to the NV1
REPLACED = ['BIOS', 'TEXMAP']
# BIOS files kept anyway (hardware access patched out in d1patches): KEY.C, fed by our input layer
BIOS_KEEP = ['key']


def replaced(d, n):
    return d in REPLACED and not (d == 'BIOS' and n in BIOS_KEEP)
# asm in kept dirs that is handled: FIX, VECMAT by tools/d1math.py (original code, renamed, wrapped);
# DIV0 by the stubs in src/d1/qpcompat.c (the game ran it in crash-on-fault mode)
HANDLED_ASM = ['fix', 'vecmat', 'div0', 'clipper', 'draw', 'globvars', 'horizon', 'instance', 'interp', 'matrix',
               'points', 'rod', 'setup', 'linear', 'lbitblt', 'scalea']
DEFS = ['/DNETWORK', '/DRELEASE', '/DNDEBUG']	# Parallax's MAIN makefile flags
CFLAGS = ['/nologo', '/c', '/W3', '/Zp1', '/J', '/O2', '/FIqpcompat.h'] + DEFS
COMPAT = os.path.join(ROOT, 'src', 'd1')
BS = chr(92)
LF, CRLF = chr(10), chr(13) + chr(10)


def objlist(src, d):
    """object names from the uncommented *_OBJS lists in a Parallax makefile (as d1bench)"""
    mk = open(os.path.join(src, d, 'MAKEFILE'), encoding='latin-1').read()
    objs, cur = [], False
    for line in mk.splitlines():
        if line.lstrip().startswith('#'):
            cur = False
            continue
        m = re.match(r'\s*(\w+_OBJS|DESCENT_OBJS)\s*\+?=(.*)', line)
        if m:
            cur, rest = True, m.group(2)
        elif cur:
            rest = line
        else:
            continue
        objs += re.findall(r'(\w+)\.obj', rest, re.I)
        if not rest.rstrip().endswith(BS):
            cur = False
    return sorted(set(o.lower() for o in objs))


def vc6_env():
    """the environment tools\\env.bat sets up (VC6, DX5, NV1 SDK)"""
    bat = os.path.join(HERE, 'env.bat')
    p = subprocess.run('cmd /c ""%s" >nul && set"' % bat, capture_output=True, text=True, shell=True)
    e = {}
    for line in p.stdout.splitlines():
        if '=' in line:
            k, v = line.split('=', 1)
            e[k] = v
    if 'INCLUDE' not in e:
        raise SystemExit('env.bat did not set up VC6')
    e['INCLUDE'] = os.pathsep.join([os.path.join(SRC, 'LIB'), os.path.join(SRC, 'INCLUDES'), e['INCLUDE']])
    cl = shutil.which('cl', path=e.get('PATH') or e.get('Path'))
    if not cl:
        raise SystemExit('cl not on env.bat PATH')
    e['QP_CL'] = cl
    return e


def _force(func, path, _exc):
    import stat
    os.chmod(path, stat.S_IWRITE)
    func(path)


def prepare(keep):
    if os.path.isdir(SRC) and keep:
        return
    if os.path.isdir(SRC):
        shutil.rmtree(SRC, onerror=_force)
    shutil.copytree(REF, SRC, ignore=shutil.ignore_patterns('.git', '*.log'))
    for root, _, files in os.walk(SRC):
        for f in files:
            if f.upper().endswith(('.C', '.H', '.ASM', '.INC')):
                p = os.path.join(root, f)
                b = open(p, 'rb').read()
                nb = b.replace(b'\x1a', b'')
                if nb != b:
                    open(p, 'wb').write(nb)
    for path, old, new, count in PATCHES:
        p = os.path.join(SRC, path)
        s = open(p, encoding='latin-1', newline='').read()
        if CRLF in s:
            old, new = old.replace(LF, CRLF), new.replace(LF, CRLF)
        n = s.count(old)
        if n == 0 or (count is not None and n != count):
            raise SystemExit('patch failed: %s: %r found %d times' % (path, old[:60], n))
        open(p, 'w', encoding='latin-1', newline='').write(s.replace(old, new))
    for path, rx, new, count in REGEX:
        p = os.path.join(SRC, path)
        s = open(p, encoding='latin-1', newline='').read()
        crlf = CRLF in s
        s = s.replace(CRLF, LF)
        s2, n = re.subn(rx, new, s, flags=re.M | re.S)
        if n == 0 or (count is not None and n != count):
            raise SystemExit('regex patch failed: %s: %r matched %d times' % (path, rx[:60], n))
        open(p, 'w', encoding='latin-1', newline='').write(s2.replace(LF, CRLF) if crlf else s2)
    void_funcs()
    for f in os.listdir(COMPAT):	# qpcompat.h (force-included) and empty stand-ins for DOS headers
        if f.lower().endswith('.h'):
            shutil.copy(os.path.join(COMPAT, f), os.path.join(SRC, 'LIB', f))


def typeless_to_void(s, fn):
    """`fn(...);` declared at column 0 with no type (implicit int), optionally extern -> void"""
    return re.sub(r'^(extern\s+)?(' + fn + r'\s*\([^;{}]*\)\s*;)', r'\1void \2', s, flags=re.M)


def blank_comments(s):
    """s with /* */ and // comments turned to spaces (newlines kept), same length"""
    return re.sub(r'/\*.*?\*/|//[^\n]*', lambda m: re.sub(r'[^\n]', ' ', m.group()), s, flags=re.S)


def top_level_start(s, pos):
    """start of the top-level item (function definition or declaration) containing pos: Parallax
    style puts a function's { at column 0, so back up to the last column-0 { before pos, then over
    its header lines to the blank line / ; / } / #line above"""
    brace = s.rfind(LF + '{', 0, pos)
    if brace < 0:
        return None
    i = brace
    while True:
        j = s.rfind(LF, 0, i)
        line = s[j + 1:i].strip()
        if j < 0 or not line or line.endswith((';', '}')) or line.startswith(('#', '//', '*/')) or line.endswith('*/'):
            return i + 1
        i = j


def void_funcs():
    """VOID_FUNCS: `void` on typeless declarations (headers and the file itself), and the
    definition's header as a prototype in front of the top-level item holding the first call
    (see d1patches.py)"""
    headers = []
    for root, _, files in os.walk(SRC):
        headers += [os.path.join(root, f) for f in files if f.upper().endswith('.H')]
    byfile = {}
    for path, fn in VOID_FUNCS:
        byfile.setdefault(path, []).append(fn)
    for path, fns in byfile.items():
        p = os.path.join(SRC, path)
        s = open(p, encoding='latin-1', newline='').read()
        crlf = CRLF in s
        s = s.replace(CRLF, LF)
        for fn in fns:
            for h in headers:
                hs = open(h, encoding='latin-1', newline='').read()
                hs2 = typeless_to_void(hs, fn)
                if hs2 != hs:
                    open(h, 'w', encoding='latin-1', newline='').write(hs2)
            s = typeless_to_void(s, fn)
            m = re.search(r'^((?:static\s+)?void\s+' + fn + r'\s*\([^)]*\))\s*(?://[^\n]*)?\n?\s*\{', s, re.M)
            if not m:
                raise SystemExit('void_funcs: no `void %s(...)` definition in %s' % (fn, path))
            proto = ' '.join(m.group(1).split()) + ';'
            use = re.search(r'\b' + fn + r'\s*\(', blank_comments(s))	# not a mention in a comment
            if use.start() >= m.start():
                continue	# first mention is the definition itself: only the declarations needed fixing
            at = top_level_start(s, use.start()) or 0
            incs = [i.end() for i in re.finditer(r'^#include[^\n]*\n', s[:use.start()], re.M)]
            if incs and at < incs[-1]:
                at = incs[-1]	# never above the includes the prototype's types come from
            s = s[:at] + proto + '\t/* qp: d1patches.VOID_FUNCS */' + LF + s[at:]
        open(p, 'w', encoding='latin-1', newline='').write(s.replace(LF, CRLF) if crlf else s)


def compile_all(env):
    results = []	# (dir, name, kind, rc, output)
    for d in DIRS:
        sd = os.path.join(SRC, d)
        od = os.path.join(OBJ, d)
        os.makedirs(od, exist_ok=True)
        for n in objlist(SRC, d):
            c = [f for f in os.listdir(sd) if f.lower() == n + '.c']
            a = [f for f in os.listdir(sd) if f.lower() == n + '.asm']
            if c and replaced(d, n):
                results.append((d, n, 'replaced', None, ''))
            elif c:
                cmd = [env['QP_CL']] + CFLAGS + ['/Fo' + os.path.join(od, n + '.obj'), c[0]]
                p = subprocess.run(cmd, cwd=sd, env=env, capture_output=True, text=True, errors='replace')
                results.append((d, n, 'c', p.returncode, p.stdout + p.stderr))
            elif a:
                results.append((d, n, 'replaced' if replaced(d, n) else 'handled' if n in HANDLED_ASM else 'asm', None, ''))
            else:
                results.append((d, n, 'missing', None, ''))
    return results


def build_ours(env):
    """the maths (Parallax's FIX.ASM / VECMAT.ASM unchanged but renamed, register wrappers, inline
    routines: tools/d1math.py, verified bit-exact by tools/mathtest.py) and our compat runtime"""
    import d1math
    gen = os.path.join(OBJ, 'OURS')
    objs, wc, _ = d1math.build(SRC, gen, env, os.path.join(CODE, 'toolchains', 'jwasm', 'JWasm.exe'), ('math', '3d', '2d'))
    res = [('OURS', os.path.basename(o), 'asm-built', 0, '') for o in objs]
    # the #pragma aux inline bodies in the compiled C files (tools/d1inl.py)
    import d1inl
    cfiles = []
    for d in DIRS:
        for n in objlist(SRC, d):
            c = [f for f in os.listdir(os.path.join(SRC, d)) if f.lower() == n + '.c']
            if c and not replaced(d, n):
                cfiles.append(d + '/' + c[0])
    text, names = d1inl.generate(SRC, cfiles)
    wi = os.path.join(gen, 'd1inlw.c')
    open(wi, 'w').write(text)
    print('inline pragma bodies: ' + ' '.join(names))
    for c in [wc, wi] + [os.path.join(COMPAT, f) for f in ['d1inline.c', 'qpcompat.c', 'qpplat.c', 'qptmap.c', 'qptdemo.c', 'qpnv.c', 'qpface.c', 'qpover.c', 'qpinterp.c', 'qpview.c', 'qptitle.c', 'qpexit.c', 'qpterr.c', 'qpfirst.c', 'qpipx.c', 'qpcredit.c']]:
        n = os.path.splitext(os.path.basename(c))[0]
        p = subprocess.run([env['QP_CL'], '/nologo', '/c', '/W3', '/O2', '/Zp1', '/J', '/I' + os.path.join(SRC, 'LIB'),
                            '/Fo' + os.path.join(gen, n + '.obj'), c],
                           cwd=gen, env=env, capture_output=True, text=True, errors='replace')
        res.append(('OURS', n, 'c', p.returncode, p.stdout + p.stderr))
    # DESCENT.SOW baker (src/sowbake.c): the model list compiled in (out/gen/sowcfg.h from
    # tools/descent_sow.txt); /Op so its doubles round as Python's (tools/py/sowbake.py, the reference)
    gen_cfg = os.path.join(OUT, 'gen')
    os.makedirs(gen_cfg, exist_ok=True)
    cfg = open(os.path.join(ROOT, 'tools', 'descent_sow.txt'), encoding='utf-8').read().replace('\r\n', '\n')
    lines = ['/* generated by tools/d1port.py from tools/descent_sow.txt: do not edit */', 'static const char sow_cfg[] =']
    lines += ['\t"%s\\n"' % l.replace('\\', '\\\\').replace('"', '\\"') for l in cfg.split('\n')]
    lines[-1] += ';'
    open(os.path.join(gen_cfg, 'sowcfg.h'), 'w').write('\n'.join(lines) + '\n')
    p = subprocess.run([env['QP_CL'], '/nologo', '/c', '/W3', '/O2', '/Op', '/D_CRT_SECURE_NO_WARNINGS', '/I' + gen_cfg,
                        '/Fo' + os.path.join(gen, 'sowbake.obj'), os.path.join(ROOT, 'src', 'sowbake.c')],
                       cwd=gen, env=env, capture_output=True, text=True, errors='replace')
    res.append(('OURS', 'sowbake', 'c', p.returncode, p.stdout + p.stderr))
    ms = os.path.join(OUT, 'makesowobj')	# makesow.exe's own main: outside d1obj (the game links all of d1obj)
    os.makedirs(ms, exist_ok=True)
    p = subprocess.run([env['QP_CL'], '/nologo', '/c', '/W3', '/O2', '/D_CRT_SECURE_NO_WARNINGS',
                        '/Fo' + os.path.join(ms, 'makesow.obj'), os.path.join(ROOT, 'src', 'makesow.c')],
                       cwd=ms, env=env, capture_output=True, text=True, errors='replace')
    res.append(('OURS', 'makesow', 'c', p.returncode, p.stdout + p.stderr))
    # the QuadPyro NV1 device (SIM backend here; QP_NV1 build later), default packing like its own build
    p = subprocess.run([env['QP_CL'], '/nologo', '/c', '/W3', '/O2', '/D_CRT_SECURE_NO_WARNINGS',
                        '/Fo' + os.path.join(gen, 'nvdev.obj'), os.path.join(ROOT, 'src', 'nvdev.c')],
                       cwd=gen, env=env, capture_output=True, text=True, errors='replace')
    res.append(('OURS', 'nvdev', 'c', p.returncode, p.stdout + p.stderr))
    # DirectSound under DIGI.C's SOS calls: default packing (DirectSound's structures; qpsos.h pins its own)
    p = subprocess.run([env['QP_CL'], '/nologo', '/c', '/W3', '/O2', '/D_CRT_SECURE_NO_WARNINGS',
                        '/DWIN32', '/I' + os.path.join(ROOT, '..', 'refs', 'dx5sdk', 'sdk', 'inc'),
                        '/Fo' + os.path.join(gen, 'qpsound.obj'), os.path.join(COMPAT, 'qpsound.c')],
                       cwd=gen, env=env, capture_output=True, text=True, errors='replace')
    res.append(('OURS', 'qpsound', 'c', p.returncode, p.stdout + p.stderr))
    # mouse and joystick on DirectInput: as qpsound.c
    p = subprocess.run([env['QP_CL'], '/nologo', '/c', '/W3', '/O2', '/D_CRT_SECURE_NO_WARNINGS', '/DWIN32',
                        '/I' + os.path.join(ROOT, '..', 'refs', 'dx5sdk', 'sdk', 'inc'),
                        '/Fo' + os.path.join(gen, 'qpinput.obj'), os.path.join(COMPAT, 'qpinput.c')],
                       cwd=gen, env=env, capture_output=True, text=True, errors='replace')
    res.append(('OURS', 'qpinput', 'c', p.returncode, p.stdout + p.stderr))
    # the NV1 variant of the device and the bridge (/DQP_NV1, NVLIB): kept apart in d1objnv,
    # tools/d1link.py swaps them in for out/d1nv1.exe
    nvo = os.path.join(OUT, 'd1objnv')
    os.makedirs(nvo, exist_ok=True)
    for c, extra in [(os.path.join(ROOT, 'src', 'nvdev.c'), ['/D_CRT_SECURE_NO_WARNINGS']),
                     (os.path.join(COMPAT, 'qpnv.c'), ['/Zp1', '/J', '/I' + os.path.join(SRC, 'LIB')])]:
        n = os.path.splitext(os.path.basename(c))[0]
        p = subprocess.run([env['QP_CL'], '/nologo', '/c', '/W3', '/O2', '/DQP_NV1'] + extra +
                           ['/Fo' + os.path.join(nvo, n + '.obj'), c], cwd=nvo, env=env, capture_output=True, text=True, errors='replace')
        res.append(('OURSNV', n, 'c', p.returncode, p.stdout + p.stderr))
    return res


def main():
    prepare('--keep' in sys.argv)
    env = vc6_env()
    res = compile_all(env)
    res += build_ours(env)
    with open(LOG, 'w') as f:
        for d, n, kind, rc, out in res:
            f.write('== %s/%s %s rc=%s' % (d, n, kind, rc) + LF + out.strip() + LF)
    ok = [r for r in res if r[2] == 'c' and r[3] == 0]
    bad = [r for r in res if r[2] == 'c' and r[3] != 0]
    asm = [r for r in res if r[2] == 'asm']
    print('C files: %d compiled, %d failed; asm in kept dirs (to port): %d; replaced dirs: %d files; missing: %d' %
          (len(ok), len(bad), len(asm), len([r for r in res if r[2] == 'replaced']), len([r for r in res if r[2] == 'missing'])))
    if '--census' in sys.argv:
        codes = collections.Counter()
        for d, n, kind, rc, out in bad:
            errs = re.findall(r'error (C\d+)', out)
            codes.update(errs)
            print('  %-7s %-10s %3d errors' % (d, n, len(errs)))
        print('commonest:', ', '.join('%s x%d' % kv for kv in codes.most_common(12)))
        print('asm:', ' '.join('%s/%s' % (d, n) for d, n, *_ in asm))
    return 0 if not bad else 1


if __name__ == '__main__':
    sys.exit(main())
