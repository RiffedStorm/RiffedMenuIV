# Script research tools

Python 3 + `cryptography`. Run with `python3 -I`.

1. `findkey.py <GTAIV.exe> <common/data/cdimages/script.img>` finds the game's AES key in your own exe and writes
   it to `tools/.ivkey` (gitignored; not shipped).
2. `img.py <some.img> <outdir>` extracts an IMG v3 archive (e.g. script.img -> .sco files).
3. `sco.py` decrypts .sco code; `calls.py <filter|-> <script.sco>...` lists native calls (needs `h2n.json`,
   name -> Complete Edition hash, made from a runtime scan of the native table; see docs/NOTES.md, batch 6).

Decompiled scripts with names: github.com/0x52617665/GTAIVMissionScripts (IV/, TLAD/, TBoGT/).
