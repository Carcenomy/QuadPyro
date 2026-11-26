"""Bit-exactness check of the ported maths against Parallax's originals (see src/d1/mathtest.c).

  python -I tools\\mathtest.py [ITERATIONS]      (from the quadpyro folder; run d1port.py first)

Reference: Open Watcom 2 (Win32 target) compiling mathtest.c against Parallax's untouched LIB
headers (so the #pragma aux register calls and inline bodies are the shipped game's), linked with
FIX.ASM and VECMAT.ASM assembled unchanged by JWasm (OMF). Inputs are copied from refs (0x1A EOF
markers stripped, as for d1bench); refs is never edited.
Port: VC6 compiling the same mathtest.c against out\\d1src headers, linked with d1inline.c, the
generated register wrappers and the renamed asm (tools/d1math.py).
Both print every result; the files must be identical.
"""
import os, sys, shutil, subprocess, filecmp

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
CODE = os.path.dirname(ROOT)
sys.path.insert(0, HERE)
import d1math  # noqa: E402
import d1port  # noqa: E402

REF = os.path.join(CODE, 'refs', 'descent')
OW = os.path.join(CODE, 'toolchains', 'ow2')
JWASM = os.path.join(CODE, 'toolchains', 'jwasm', 'JWasm.exe')
MT = os.path.join(ROOT, 'out', 'mathtest')
TEST = os.path.join(ROOT, 'src', 'd1', 'mathtest.c')


def run(cmd, cwd=None, env=None):
    p = subprocess.run(cmd, cwd=cwd, env=env, capture_output=True, text=True, errors='replace')
    if p.returncode != 0:
        raise SystemExit('FAILED: %s\n%s' % (' '.join(cmd), p.stdout + p.stderr))
    return p.stdout + p.stderr


def reference(n):
    d = os.path.join(MT, 'ref')
    src = os.path.join(d, 'src')
    if os.path.isdir(d):
        shutil.rmtree(d)
    for sub in ('LIB', 'INCLUDES', 'FIX', 'VECMAT'):
        shutil.copytree(os.path.join(REF, sub), os.path.join(src, sub))
    for root, _, files in os.walk(src):
        for f in files:
            p = os.path.join(root, f)
            b = open(p, 'rb').read()
            if b'\x1a' in b:
                open(p, 'wb').write(b.replace(b'\x1a', b''))
    objs = []
    for a in ('FIX/FIX.ASM', 'VECMAT/VECMAT.ASM'):
        o = os.path.join(d, os.path.basename(a).lower().replace('.asm', '.obj'))
        run([JWASM, '-q', '-omf', '-I' + os.path.join(src, 'LIB'), '-I' + os.path.join(src, 'INCLUDES'), '-Fo' + o, os.path.join(src, a)])
        objs.append(o)
    env = dict(os.environ)
    env['WATCOM'] = OW
    env['PATH'] = os.pathsep.join([os.path.join(OW, 'binnt64'), os.path.join(OW, 'binnt'), env['PATH']])
    env['INCLUDE'] = os.pathsep.join([os.path.join(src, 'LIB'), os.path.join(OW, 'h'), os.path.join(OW, 'h', 'nt')])
    env['LIB'] = os.pathsep.join([os.path.join(OW, 'lib386'), os.path.join(OW, 'lib386', 'nt')])
    exe = os.path.join(d, 'mathtest_wc.exe')
    wcl = shutil.which('wcl386', path=env['PATH'])
    # Parallax's C flags as d1bench: -zp1 (packing) -5r (register calls); Watcom char unsigned by default
    run([wcl, '-q', '-bt=nt', '-l=nt', '-zp1', '-5r', '-dNETWORK', '-dRELEASE', '-dNDEBUG', '-fe=' + exe, TEST] + objs, cwd=d, env=env)
    out = os.path.join(MT, 'ref.txt')
    run([exe, out, str(n)], cwd=d)
    return out


def port(n):
    d = os.path.join(MT, 'port')
    os.makedirs(d, exist_ok=True)
    env = d1port.vc6_env()
    objs, wc, _ = d1math.build(d1port.SRC, os.path.join(d, 'gen'), env, JWASM)
    exe = os.path.join(d, 'mathtest_vc.exe')
    run([env['QP_CL'], '/nologo', '/W1', '/Zp1', '/J', '/O2', '/I' + os.path.join(d1port.SRC, 'LIB'), '/Fe' + exe, '/Fo' + d + os.sep,
         TEST, wc, os.path.join(ROOT, 'src', 'd1', 'd1inline.c')] + objs, cwd=d, env=env)
    out = os.path.join(MT, 'port.txt')
    run([exe, out, str(n)], cwd=d)
    return out


def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 20000
    os.makedirs(MT, exist_ok=True)
    r = reference(n)
    p = port(n)
    lr, lp = open(r).read().splitlines(), open(p).read().splitlines()
    print('reference %d lines, port %d lines' % (len(lr), len(lp)))
    if filecmp.cmp(r, p, shallow=False):
        print('MATHTEST IDENTICAL')
        return 0
    bad = [(a, b) for a, b in zip(lr, lp) if a != b]
    print('MATHTEST DIFFERS: %d lines' % (len(bad) + abs(len(lr) - len(lp))))
    for a, b in bad[:15]:
        print('  ref  ' + a)
        print('  port ' + b)
    return 1


if __name__ == '__main__':
    sys.exit(main())
