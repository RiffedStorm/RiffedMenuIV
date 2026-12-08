# Run inside a folder of decompiled IV scripts (<name>.txt), see README.md.
import re, sys, glob, os
src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'passfail.py')).read().split('rows = []')[0].replace("d = sys.argv[1]", "d='.'")
exec(src)
def switch_cases(body):
    out = []   # (var, case, [calls])
    for m in re.finditer(r'switch \(l_U(\d+)\)\s*\{', body):
        var = int(m.group(1))
        depth = 0; i = m.end() - 1
        for j in range(i, len(body)):
            if body[j] == '{': depth += 1
            elif body[j] == '}':
                depth -= 1
                if depth == 0: break
        blk = body[i:j]
        parts = re.split(r'\n\s*case (-?\d+):', blk)
        for k in range(1, len(parts), 2):
            cs = parts[k+1].split('break;')[0]
            out.append((var, int(parts[k]), call_re.findall(cs)))
    return out
rows = []; missing = []
files = sorted(glob.glob('*.txt'))
for path in files:
    name = path[:-4]
    text = open(path, errors='replace').read()
    if 'SET_MISSION_FLAG( 1 )' not in text or name == 'main': continue
    funcs = parse(text)
    gp = reach(funcs, ['REGISTER_MISSION_PASSED'])
    gf = reach(funcs, ['PLAYSTATS_MISSION_FAILED'])
    ck = checks(text, funcs)
    entry = None
    pf = flags(funcs, gp, gf)
    if len(pf) == 1:
        entry = ('flag', list(pf)[0], 1)
    else:
        cands = []
        for var, case, calls in switch_cases(funcs.get('main', '')):
            if calls and any(c in gp and c not in gf for c in calls):
                cands.append((var, case))
        vars_ = {v for v, c in cands}
        if len(cands) == 1 or (len(vars_) == 1 and len(cands) >= 1):
            entry = ('stage', cands[-1][0], cands[-1][1])
        elif cands:
            missing.append((name, 'several: %s' % cands))
    if entry and len(ck) >= 2:
        rows.append((name, entry, ck))
    elif not entry and not any(m[0] == name for m in missing):
        missing.append((name, 'no pattern'))
    elif entry:
        missing.append((name, 'no checks'))
print(f'// {len(rows)} missions', file=sys.stderr)
for m in missing: print('MISS', m, file=sys.stderr)
for name, (kind, var, val), ck in rows:
    cs = ", ".join("{ %d, 0x%08X }" % c for c in ck)
    print('    { "%s", %d, %d, { %s } },   // %s' % (name, var, val, cs, kind))
