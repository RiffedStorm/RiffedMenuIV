# Script research tools

Python 3 + `cryptography`. Run with `python3 -I`.

1. `findkey.py <GTAIV.exe> <common/data/cdimages/script.img>` finds the game's AES key in your own exe and writes
   it to `tools/.ivkey` (gitignored; not shipped).
2. `img.py <some.img> <outdir>` extracts an IMG v3 archive (e.g. script.img -> .sco files).
3. `sco.py` decrypts .sco code; `calls.py <filter|-> <script.sco>...` lists native calls (needs `h2n.json`,
   name -> Complete Edition hash, made from a runtime scan of the native table; see docs/NOTES.md, batch 6).

4. Mission pass tables (src/missionpass.cpp), run inside a folder of decompiled IV scripts (`<name>.txt`):
   `passtable.py` prints the per-mission "passed" flag or final stage, `skeys.py` lists the missions whose debug
   skip key leads to their pass routine.

Decompiled scripts with names: github.com/0x52617665/GTAIVMissionScripts (IV/, TLAD/, TBoGT/).
