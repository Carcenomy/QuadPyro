"""Link the Parallax game build (out/d1obj, from tools/d1port.py) into out/d1game.exe.

  python -I tools\\d1link.py

Prints unresolved symbols (sorted) if the link fails. Console subsystem for now: the platform layer
prints its notes to stderr.
"""
import glob, os, re, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import d1port  # noqa: E402

LIBS = ['kernel32.lib', 'user32.lib', 'gdi32.lib', 'winmm.lib']


def main():
    env = d1port.vc6_env()
    out = d1port.OUT
    objs = sorted(glob.glob(os.path.join(d1port.OBJ, '*', '*.obj')))
    rsp = os.path.join(out, 'd1link.rsp')
    open(rsp, 'w').write('\n'.join('"%s"' % o for o in objs))
    link = os.path.join(os.path.dirname(env['QP_CL']), 'link.exe')
    exe = os.path.join(out, 'd1game.exe')
    # /SECTION:.text,ERW: 2D/SCALEA.ASM's sprite scaler patches its own code (as it did under DOS/4GW)
    p = subprocess.run([link, '/nologo', '/subsystem:console', '/SECTION:.text,ERW', '/out:' + exe, '/map:' + os.path.join(out, 'd1game.map'),
                        '@' + rsp] + LIBS, cwd=out, env=env, capture_output=True, text=True, errors='replace')
    text = p.stdout + p.stderr
    open(os.path.join(out, 'd1link.log'), 'w').write(text)
    unres = sorted(set(re.findall(r'unresolved external symbol (\S+)', text)))
    dup = sorted(set(re.findall(r'(\S+) already defined in', text)))
    print('%d objects; rc=%d; %d unresolved; %d duplicate' % (len(objs), p.returncode, len(unres), len(dup)))
    for u in unres:
        print('  unresolved ' + u)
    for d in dup:
        print('  duplicate  ' + d)
    other = [l for l in text.splitlines() if 'LNK' in l and 'unresolved' not in l and 'already defined' not in l]
    for l in other[:20]:
        print('  ' + l.strip())
    return p.returncode


if __name__ == '__main__':
    sys.exit(main())
