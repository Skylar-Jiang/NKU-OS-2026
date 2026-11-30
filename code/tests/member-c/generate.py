from pathlib import Path
import re,json,hashlib
src=Path('kern/process/proc.c').read_text()
names={'alloc_proc':'static struct proc_struct *','proc_run':'void','copy_files':'static int','put_files':'static void','copy_mm':'static int','copy_thread':'static void','set_links':'static void','do_fork':'int'}
parts=[];records={}
for name,ret in names.items():
 m=re.search(r'\b'+name+r'\s*\([^;]*?\)\s*\{',src);assert m,name
 i=m.end()-1;depth=0
 while True:
  depth += {'{':1,'}':-1}.get(src[i],0)
  if not depth:break
  i+=1
 body=src[m.start():i+1];parts.append(ret+' '+body)
 records[name]=hashlib.sha256(body.encode()).hexdigest()
Path('tests/member-c/build/functions.h').write_text('\n\n'.join(parts))
Path('tests/member-c/results/extracted-functions.json').write_text(json.dumps(records,indent=2)+'\n')
