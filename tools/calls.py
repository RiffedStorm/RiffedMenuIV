import sys, glob, struct, json
sys.path.insert(0,'.')
from sco import load
h2n = {v: k for k, v in json.load(open('h2n.json')).items()}
def consts(b, i, n=40):
    # best-effort: decode pushes just before i
    out = []; j = max(0, i - n)
    s = b[j:i]
    k = 0
    while k < len(s):
        op = s[k]
        if op == 0x2a and k + 5 <= len(s): out.append('%.2f' % struct.unpack_from('<f', s, k+1)[0]); k += 5
        elif op == 0x29 and k + 5 <= len(s): out.append(str(struct.unpack_from('<i', s, k+1)[0])); k += 5
        elif op == 0x28 and k + 3 <= len(s): out.append(str(struct.unpack_from('<h', s, k+1)[0])); k += 3
        elif 0x50 <= op <= 0xff and op not in (0x2a,): out.append('#%d' % (op - 0x60)); k += 1
        else: k += 1
    return ' '.join(out[-8:])
def calls(p, filt=None):
    b = load(p)[1]
    for i in range(len(b) - 7):
        if b[i] != 0x2d: continue
        h = struct.unpack_from('<I', b, i + 3)[0]
        n = h2n.get(h, None)
        if n is None and filt: continue
        if filt and not any(f in n for f in filt): continue
        yield i, b[i+1], n or hex(h), consts(b, i)
if __name__ == '__main__':
    for p in sys.argv[2:]:
        print('==', p)
        filt = sys.argv[1].split(',') if sys.argv[1] != '-' else None
        for i, a, n, c in calls('sco_iv/' + p, filt): print(' %5d %-34s args=%d  [%s]' % (i, n, a, c))
