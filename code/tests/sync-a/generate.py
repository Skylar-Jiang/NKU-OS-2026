"""Compile exact production function bodies; do not reimplement their logic."""
from pathlib import Path
import re, hashlib, json
root=Path(__file__).resolve().parents[2]
def extract(s,name):
    m=re.search(r'(?m)^[ \t]*(?:static[ \t]+)?[A-Za-z_][A-Za-z0-9_ \t\n\*]*?\b'+name+r'\s*\([^;{}]*\)\s*(?:/\*[\s\S]*?\*/\s*)?\{',s)
    assert m,name
    pos=s.index('{',m.start(),m.end());depth=0
    for t in re.finditer(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|[{}]',s[pos:],re.S):
        if t.group()=='{':depth+=1
        elif t.group()=='}':
            depth-=1
            if depth==0:return s[m.start():pos+t.end()]
    raise ValueError(name)
out=[]; hashes={}
for rel,names in [('kern/sync/monitor.c',['monitor_init','monitor_free','cond_wait','cond_signal']),('kern/sync/check_sync.c',['phi_test_condvar','phi_take_forks_condvar','phi_put_forks_condvar','phi_test_sema','phi_take_forks_sema','phi_put_forks_sema'])]:
    s=(root/rel).read_text(encoding='utf8')
    for name in names:
        body=extract(s,name);out.append(body);hashes[name]=hashlib.sha256(body.encode()).hexdigest()
dest=root/'tests/sync-a/build';dest.mkdir(exist_ok=True)
(dest/'production.inc').write_text('\n\n'.join(out),encoding='utf8')
(dest/'extracted-functions.json').write_text(json.dumps(hashes,indent=2),encoding='utf8')
