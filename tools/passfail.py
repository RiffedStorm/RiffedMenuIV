# Shared helpers (function parsing, call reachability); passtable.py and skeys.py reuse the part before the main loop.
import re, sys, os, struct, glob
d = sys.argv[1]
func_re = re.compile(r'^(?:void|int|float|boolean|unknown|var|char\*?|vector) (\w+)\(.*\)\s*$', re.M)
def parse(text):
    funcs = {}
    ms = list(func_re.finditer(text))
    for i, m in enumerate(ms):
        end = ms[i+1].start() if i+1 < len(ms) else len(text)
        funcs[m.group(1)] = text[m.end():end]
    return funcs
call_re = re.compile(r'\b(sub_\d+)\s*\(')
def reach(funcs, natives):
    good = {f for f, b in funcs.items() if any(n + '(' in b.replace(' (', '(') for n in natives)}
    changed = True
    while changed:
        changed = False
        for f, b in funcs.items():
            if f in good: continue
            if any(c in good for c in call_re.findall(b)):
                good.add(f); changed = True
    return good
def block_after(body, pos):
    # body[pos:] starts after the if condition; find the { ... } block
    i = body.find('{', pos)
    if i < 0 or body[pos:i].strip(): return ''
    depth = 0
    for j in range(i, len(body)):
        if body[j] == '{': depth += 1
        elif body[j] == '}':
            depth -= 1
            if depth == 0: return body[i:j+1]
    return ''
cond_re = re.compile(r'if \(l_U(\d+)(?: == 1)?\)\s*\n')
def flags(funcs, good, bad):
    found = {}
    for f, b in funcs.items():
        for m in cond_re.finditer(b):
            blk = block_after(b, m.end())
            calls = call_re.findall(blk)
            # direct call to a reaching function, early in the block
            if any(c in good and c not in bad for c in calls[:4]):
                found.setdefault(int(m.group(1)), set()).add(f)
    return found
def checks(text, funcs, n=3):
    main = funcs.get('main', '')
    out = []
    for m in re.finditer(r'^\s+l_U(\d+) = (-?\d+(?:\.\d+)?);\s*$', main, re.M):
        idx, val = int(m.group(1)), m.group(2)
        if len(re.findall(r'\bl_U%d\b(?!\.)' % idx, text)) and len(re.findall(r'\bl_U%d (?:=|\+=|-=|\+\+|--)' % idx, text)) == 1 and \
           not re.search(r'ref l_U%d\b' % idx, text):
            if '.' in val:
                v = struct.unpack('<I', struct.pack('<f', float(val)))[0]
            else:
                v = int(val) & 0xFFFFFFFF
            if v in (0, 1): continue
            out.append((idx, v))
    return out[:n]
rows = []
for path in sorted(glob.glob(os.path.join(d, '*.txt'))):
    name = os.path.basename(path)[:-4]
    text = open(path, errors='replace').read()
    if 'SET_MISSION_FLAG( 1 )' not in text: continue
    funcs = parse(text)
    gp = reach(funcs, ['REGISTER_MISSION_PASSED'])
    gf = reach(funcs, ['PLAYSTATS_MISSION_FAILED'])
    pf = flags(funcs, gp, gf)
    ff = flags(funcs, gf, gp)
    ck = checks(text, funcs)
    p = sorted(pf); f = sorted(ff)
    rows.append((name, p, f, ck))
    print(f"{name:12} pass {p} fail {f} checks {len(ck)}", file=sys.stderr)
ok = [r for r in rows if len(r[1]) == 1 and len(r[2]) == 1 and len(r[3]) >= 2]
print(f"// {len(ok)} of {len(rows)} missions", file=sys.stderr)
for name, p, f, ck in ok:
    cs = ", ".join("{%d, 0x%08X}" % c for c in ck)
    print('    { "%s", %d, %d, { %s } },' % (name, p[0], f[0], cs))
