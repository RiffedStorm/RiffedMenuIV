import sys, struct
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
exe = open(sys.argv[1],'rb').read()
blk = open(sys.argv[2],'rb').read(16)
def dec(key, b):
    d = Cipher(algorithms.AES(key), modes.ECB()).decryptor()
    for _ in range(16): b = d.update(b)
    return b
tried = 0
for off in range(0, len(exe)-32, 4):
    k = exe[off:off+32]
    if len(set(k)) < 26: continue
    tried += 1
    if dec(k, blk)[:4] == b'\x52\x2a\x4e\xa9':
        print("KEY at", hex(off)); open(__import__('os').path.join(__import__('os').path.dirname(__file__), '.ivkey'), 'w').write(k.hex()); break
print("tried", tried, file=sys.stderr)
