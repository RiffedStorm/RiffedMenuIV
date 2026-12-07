import sys, struct, os, glob
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
import pathlib
KEY = bytes.fromhex((pathlib.Path(__file__).parent / '.ivkey').read_text().strip())   # written by findkey.py
def dec(b):
    n = len(b) & ~15
    d = Cipher(algorithms.AES(KEY), modes.ECB()).decryptor()
    x = b[:n]
    for _ in range(16): x = d.update(x)
    return x + b[n:]
def load(p):
    d = open(p,'rb').read()
    ident, code, nloc, nglob, flags, sig = struct.unpack_from('<IIIIII', d)
    body = d[24:24+code]
    if ident == 0x0e726373: body = dec(body)
    loc = d[24+code:24+code+nloc*4]
    if ident == 0x0e726373: loc = dec(loc)
    return ident, body, loc
def joaat(s):
    h = 0
    for c in s.encode():
        h = (h + c) & 0xffffffff; h = (h + (h << 10)) & 0xffffffff; h ^= h >> 6
    h = (h + (h << 3)) & 0xffffffff; h ^= h >> 11; h = (h + (h << 15)) & 0xffffffff
    return h
if __name__ == '__main__':
    for p in sorted(glob.glob(sys.argv[1] + '/*.sco'))[:3]:
        i, b, l = load(p); print(os.path.basename(p), hex(i), len(b), b[:24].hex())
    for nm in ['WAIT','wait']:
        h = struct.pack('<I', joaat(nm)); 
        print(nm, sum(load(p)[1].count(h) for p in glob.glob(sys.argv[1]+'/*.sco')))
