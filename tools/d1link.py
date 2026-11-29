"""Link the Parallax game build (out/d1obj, from tools/d1port.py) into out/d1game.exe.

  python -I tools\\d1link.py

Prints unresolved symbols (sorted) if the link fails. Console subsystem for now: the platform layer
prints its notes to stderr.
"""
import glob, os, re, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import d1port  # noqa: E402

LIBS = ['kernel32.lib', 'user32.lib', 'gdi32.lib', 'winmm.lib', 'dsound.lib', 'dinput.lib', 'dxguid.lib', 'wsock32.lib']


def main():
    # never link stale objects: refuse if the last d1port run had a failed file
    failed = re.findall(r'^== (\S+) \S+ rc=([1-9]\d*)', open(d1port.LOG).read(), re.M)
    if failed:
        print('d1link: last d1port build failed (%s): not linking' % ', '.join(f for f, _ in failed))
        return 1
    rc = make_res()
    if rc:
        return rc
    rc = link_one('d1game', [], LIBS)	# console: headless runs on the build PC print their notes
    if rc == 0:	# GUI subsystem (no DOS box); main() still the entry, notes go to d1err.log
        rc = link_one('d1nv1', ['nvdev', 'qpnv'], LIBS + ['advapi32.lib', 'ddraw.lib', 'nvw32ms.lib', 'nvvmms.lib', 'nvlib.lib'],
                      ['/subsystem:windows', '/entry:mainCRTStartup'])
    if rc == 0:
        rc = link_makesow()
    return rc


def make_res():
    """out/quadpyro.res from res/quadpyro.rc (the icon), linked into every exe"""
    env = d1port.vc6_env()
    rcexe = os.path.join(os.path.dirname(env['QP_CL']), '..', '..', 'Common', 'MSDev98', 'Bin', 'rc.exe')
    p = subprocess.run([rcexe, '/fo', os.path.join(d1port.OUT, 'quadpyro.res'), os.path.join(d1port.ROOT, 'res', 'quadpyro.rc')],
                       cwd=os.path.join(d1port.ROOT, 'res'), env=env, capture_output=True, text=True, errors='replace')
    if p.returncode:
        print('rc: failed: ' + p.stdout + p.stderr)
    return p.returncode


def link_makesow():
    """makesow.exe: Win32 console tool, src/makesow.c + the game's baker (src/sowbake.c)"""
    env = d1port.vc6_env()
    out = d1port.OUT
    link = os.path.join(os.path.dirname(env['QP_CL']), 'link.exe')
    objs = [os.path.join(out, 'makesowobj', 'makesow.obj'), os.path.join(d1port.OBJ, 'OURS', 'sowbake.obj'), os.path.join(out, 'quadpyro.res')]
    p = subprocess.run([link, '/nologo', '/subsystem:console', '/out:' + os.path.join(out, 'makesow.exe')] + objs + ['kernel32.lib', 'user32.lib'],
                       cwd=out, env=env, capture_output=True, text=True, errors='replace')
    text = p.stdout + p.stderr
    unres = sorted(set(re.findall(r'unresolved external symbol (\S+)', text)))
    print('makesow: rc=%d; %d unresolved' % (p.returncode, len(unres)))
    for l in text.splitlines():
        if 'LNK' in l: print('  ' + l.strip())
    return p.returncode


def link_one(name, swap, libs, sub=('/subsystem:console',)):
    """swap: OURS objects replaced by their /DQP_NV1 builds from out/d1objnv"""
    env = d1port.vc6_env()
    out = d1port.OUT
    objs = [o for o in sorted(glob.glob(os.path.join(d1port.OBJ, '*', '*.obj')))
            if not (os.path.basename(os.path.dirname(o)) == 'OURS' and os.path.splitext(os.path.basename(o))[0] in swap)]
    objs += [os.path.join(out, 'd1objnv', n + '.obj') for n in swap]
    objs.append(os.path.join(out, 'quadpyro.res'))
    rsp = os.path.join(out, name + '.rsp')
    open(rsp, 'w').write('\n'.join('"%s"' % o for o in objs))
    link = os.path.join(os.path.dirname(env['QP_CL']), 'link.exe')
    exe = os.path.join(out, name + '.exe')
    # /SECTION:.text,ERW: 2D/SCALEA.ASM's sprite scaler patches its own code (as it did under DOS/4GW)
    p = subprocess.run([link, '/nologo'] + list(sub) + ['/SECTION:.text,ERW', '/out:' + exe, '/map:' + os.path.join(out, name + '.map'),
                        '@' + rsp] + libs, cwd=out, env=env, capture_output=True, text=True, errors='replace')
    text = p.stdout + p.stderr
    open(os.path.join(out, name + '.link.log'), 'w').write(text)
    unres = sorted(set(re.findall(r'unresolved external symbol (\S+)', text)))
    dup = sorted(set(re.findall(r'(\S+) already defined in', text)))
    print('%s: %d objects; rc=%d; %d unresolved; %d duplicate' % (name, len(objs), p.returncode, len(unres), len(dup)))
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
