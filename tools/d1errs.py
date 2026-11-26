"""Group the errors in out\\d1port.log by message (identifiers kept), with count and first location.

  python -I tools\\d1errs.py [DIR ...]     default: the directories we keep (not BIOS / 3D / TEXMAP)
"""
import os, re, sys, collections

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LOG = os.path.join(ROOT, 'out', 'd1port.log')
KEEP = ['MISC', 'FIX', 'CFILE', '2D', 'IFF', 'DIV', 'MEM', 'VECMAT', 'MAIN']

dirs = sys.argv[1:] or KEEP
cur = None
groups = collections.OrderedDict()
for line in open(LOG, errors='replace'):
    m = re.match(r'== (\w+)/(\w+) ', line)
    if m:
        cur = (m.group(1), m.group(2))
        continue
    if not cur or cur[0] not in dirs:
        continue
    m = re.search(r'([^\\/]+)\((\d+)\) : ((?:fatal )?error C\d+|warning C4226): (.*)', line)
    if not m:
        continue
    key = m.group(3) + ': ' + m.group(4).strip()
    loc = '%s(%s)' % (m.group(1), m.group(2))
    g = groups.setdefault(key, [0, loc, set()])
    g[0] += 1
    g[2].add(cur[0] + '/' + cur[1])
for key, (n, loc, files) in sorted(groups.items(), key=lambda kv: -kv[1][0]):
    print('%3d  %-22s %s   [%s]' % (n, loc, key[:110], ' '.join(sorted(files))[:80]))
