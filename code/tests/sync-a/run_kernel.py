#!/usr/bin/env python3
"""Run unchanged official tests on a private source copy, optionally with GDB."""
from pathlib import Path
import os,shutil,subprocess,tempfile,time,sys
root=Path(__file__).resolve().parents[2]
results=root/'tests/sync-a/results';results.mkdir(exist_ok=True)
debug='--gdb' in sys.argv
with tempfile.TemporaryDirectory(prefix='lab7-a-verify-') as temp:
    code=Path(temp)/'code'
    shutil.copytree(root,code,ignore=shutil.ignore_patterns('obj','bin','build','results','__pycache__','.qemu.out','.gdb.in'))
    subprocess.run([sys.executable,str(code/'tools/inject.py'),str(code)],check=True)
    with (results/'kernel-build.txt').open('w') as log:
        subprocess.run(['make','-j4'],cwd=code,stdout=log,stderr=subprocess.STDOUT,check=True)
    qlog=results/('gdb-qemu.txt' if debug else 'qemu.txt')
    cmd=[os.environ.get('QEMU','qemu-system-riscv64'),'-machine','virt','-nographic','-bios','default','-device',f'loader,file={code}/bin/ucore.img,addr=0x80200000','-monitor','none']
    if debug:cmd+=['-S','-gdb','tcp:127.0.0.1:12478']
    with qlog.open('w') as log:
        p=subprocess.Popen(cmd,stdout=log,stderr=subprocess.STDOUT,stdin=subprocess.DEVNULL)
        try:
            if debug:
                time.sleep(.5)
                with (results/'gdb.txt').open('w') as glog:
                    subprocess.run([os.environ.get('GDB','riscv64-unknown-elf-gdb'),'-q','-batch',str(code/'bin/kernel'),'-x',str(root/'tests/sync-a/observe.gdb')],stdout=glog,stderr=subprocess.STDOUT,check=True,timeout=45)
            p.wait(timeout=60)
        finally:
            if p.poll() is None:p.terminate();p.wait(timeout=5)
    text=qlog.read_text()
    for marker in ['[Test 1] Condition Variable: PASS','[Test 2] Philosopher Monitor: PASS','init check memory pass.']:
        assert marker in text,marker
    assert 'kernel panic' not in text
    assert p.returncode==0,p.returncode
    print('PASS real QEMU: official tests + semaphore regression + clean shutdown'+(' + GDB blocking/handoff' if debug else ''))
