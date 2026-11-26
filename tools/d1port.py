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
from d1patches import PATCHES  # noqa: E402

DIRS = ['MISC', 'FIX', 'CFILE', '2D', 'BIOS', 'IFF', 'DIV', 'MEM', 'VECMAT', '3D', 'TEXMAP', 'MAIN']
DEFS = ['/DNETWORK', '/DRELEASE', '/DNDEBUG']	# Parallax's MAIN makefile flags
CFLAGS = ['/nologo', '/c', '/W2', '/Zp1', '/J', '/O2'] + DEFS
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


def compile_all(env):
    results = []	# (dir, name, kind, rc, output)
    for d in DIRS:
        sd = os.path.join(SRC, d)
        od = os.path.join(OBJ, d)
        os.makedirs(od, exist_ok=True)
        for n in objlist(SRC, d):
            c = [f for f in os.listdir(sd) if f.lower() == n + '.c']
            a = [f for f in os.listdir(sd) if f.lower() == n + '.asm']
            if c:
                cmd = [env['QP_CL']] + CFLAGS + ['/Fo' + os.path.join(od, n + '.obj'), c[0]]
                p = subprocess.run(cmd, cwd=sd, env=env, capture_output=True, text=True, errors='replace')
                results.append((d, n, 'c', p.returncode, p.stdout + p.stderr))
            elif a:
                results.append((d, n, 'asm', None, ''))
            else:
                results.append((d, n, 'missing', None, ''))
    return results


def main():
    prepare('--keep' in sys.argv)
    env = vc6_env()
    res = compile_all(env)
    with open(LOG, 'w') as f:
        for d, n, kind, rc, out in res:
            f.write('== %s/%s %s rc=%s' % (d, n, kind, rc) + LF + out.strip() + LF)
    ok = [r for r in res if r[2] == 'c' and r[3] == 0]
    bad = [r for r in res if r[2] == 'c' and r[3] != 0]
    asm = [r for r in res if r[2] == 'asm']
    print('C files: %d compiled, %d failed; asm (to replace): %d; missing: %d' %
          (len(ok), len(bad), len(asm), len([r for r in res if r[2] == 'missing'])))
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
