"""Resolve addresses (hex) against out/d1game.map: python -I tools/d1addr.py ADDR [ADDR...] or - (stdin: qpwatch / CRASH lines)"""
import re, sys, os
MAP = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'out', 'd1game.map')
syms = []
for l in open(MAP):
    m = re.match(r'\s*000[12]:[0-9a-f]+\s+(\S+)\s+([0-9a-f]{8})\s+f?\s*(\S+)', l)
    if m:
        syms.append((int(m.group(2), 16), m.group(1), m.group(3)))
syms.sort()
lo, hi = syms[0][0], syms[-1][0] + 0x10000
def look(a):
    best = None
    for s in syms:
        if s[0] <= a:
            best = s
        else:
            break
    return '%s+%x(%s)' % (best[1], a - best[0], best[2]) if best else hex(a)
args = sys.argv[1:]
if args == ['-']:
    for line in sys.stdin:
        addrs = [int(x, 16) for x in re.findall(r'\b([0-9a-f]{8})\b', line)]
        code = [look(a) for a in addrs if lo <= a < 0x00500000]
        print(line.split(' ')[0], ' '.join(code))
else:
    for a in args:
        print(look(int(a, 16)))
