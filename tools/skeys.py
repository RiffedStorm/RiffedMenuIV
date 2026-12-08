# Run inside a folder of decompiled IV scripts (<name>.txt), see README.md.
import re, sys, glob, os
src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'passfail.py')).read().split('rows = []')[0].replace("d = sys.argv[1]", "d='.'")
exec(src)
good=[]; bad=[]
for path in sorted(glob.glob('*.txt')):
    name=path[:-4]
    text=open(path,errors='replace').read()
    if 'SET_MISSION_FLAG( 1 )' not in text or name=='main': continue
    funcs=parse(text)
    gp=reach(funcs,['REGISTER_MISSION_PASSED'])
    hits=[]
    for f,b in funcs.items():
        for m in re.finditer(r'IS_KEYBOARD_KEY_(?:JUST_)?PRESSED\( 31 \)\)+\s*\n\s*\{', b):
            blk=block_after(b, m.end()-1) if False else b[m.end()-1:m.end()+600]
            calls=call_re.findall(blk.split('}')[0] if '}' in blk else blk)
            # collect calls in the immediate block (until matching brace)
            depth=0; body=''
            for ch in b[m.end()-1:]:
                body+=ch
                if ch=='{': depth+=1
                elif ch=='}':
                    depth-=1
                    if depth==0: break
            calls=call_re.findall(body)
            ok=any(c in gp for c in calls)
            # is the containing function reachable from main?
            hits.append((f, ok, calls[:3]))
    if not hits: continue
    reach_main=set(); st=['main']
    while st:
        x=st.pop()
        if x in reach_main: continue
        reach_main.add(x); st+=call_re.findall(funcs.get(x,''))
    oks=[h for h in hits if h[1] and h[0] in reach_main]
    (good if oks else bad).append((name, hits))
print('instant via S:', len(good)); print(' '.join(n for n,_ in good))
print('S but not pass/reachable:', ' '.join(n for n,_ in bad))
