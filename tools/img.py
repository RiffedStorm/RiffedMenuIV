import sys, struct, os
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
import pathlib
KEY = bytes.fromhex((pathlib.Path(__file__).parent / '.ivkey').read_text().strip())   # written by findkey.py
def dec(b):
    n = len(b) & ~15
    d = Cipher(algorithms.AES(KEY), modes.ECB()).decryptor()
    x = b[:n]
    for _ in range(16): x = d.update(x)
    return x + b[n:]
path, out = sys.argv[1], sys.argv[2]
f = open(path,'rb'); data = f.read()
hdr = dec(data[:16]) + data[16:20]
magic, ver, n, tsize = struct.unpack_from('<IIII', hdr)
esz, = struct.unpack_from('<H', hdr, 16)
print(hex(magic), ver, n, tsize, esz)
toc = dec(data[20:20+tsize])
os.makedirs(out, exist_ok=True)
ents = [struct.unpack_from('<IIIHH', toc, i*16) for i in range(n)]
names = toc[n*16:].split(b'\0')[:n]
for (size, rtype, off, blocks, pad), nm in zip(ents, names):
    raw = data[off*2048: off*2048 + blocks*2048 - (pad & 0x7ff)]
    open(os.path.join(out, nm.decode()), 'wb').write(raw)
print(len(names), names[:8])
