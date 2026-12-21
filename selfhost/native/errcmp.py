#!/usr/bin/env python3
"""So sánh mã thoát (và ELF khi cả hai thành công) của cg_main với veldanc --native trên tests/*. Dùng: VELDANC=... GEN=cg.veldanava.bin python3 selfhost/native/errcmp.py"""
import os, subprocess, glob, sys
ROOT=os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); GEN=os.environ.get('GEN','/tmp/gen/cg.veldanava.bin'); VC=os.environ.get('VELDANC','veldanc')
import tempfile; tmp=tempfile.mkdtemp(prefix='errcmp_'); os.makedirs(tmp, exist_ok=True)
files=[]
for d in ['tests/negative','tests/ownership','tests/native_errors','tests/positive','tests/native']:
    files+=sorted(glob.glob(os.path.join(ROOT,d,'*.veldanava')))
# Khoảng trống đã biết (xem check_gen.py): selfhost chưa có trả về mảng cục bộ theo giá trị.
KNOWN_GAPS={'return_local_array','test_return_local_array','return_local_len_mismatch','return_local_stmt_call','cap_array_over','cap_frame_bytes',
    # Bộ tự chủ chưa có: builtin cataclysm_of_fatality (thêm vào C++ khi bỏ VM) và FFI (extern).
    'panic_string_literal','test_extern_labs'}
files=[f for f in files if os.path.splitext(os.path.basename(f))[0] not in KNOWN_GAPS]
ok=bad=0; rows=[]
for f in files:
    rel=os.path.relpath(f,ROOT)
    c=os.path.join(tmp,'c.elf'); v=os.path.join(tmp,'v.elf')
    for p in (c,v):
        if os.path.exists(p): os.remove(p)
    r1=subprocess.run([VC,f,'--native','-o',c],cwd=ROOT,capture_output=True,text=True,timeout=300)
    r2=subprocess.run([GEN,f,v],cwd=ROOT,capture_output=True,text=True,timeout=300)
    rc1=r1.returncode; rc2=r2.returncode
    same_rc = (rc1==0)==(rc2==0) and (rc1==0 or rc2==0 or rc1==rc2)
    if rc1==0 and rc2==0:
        same = open(c,'rb').read()==open(v,'rb').read()
    else:
        same = same_rc
    if same and (rc1==0)==(rc2==0):
        ok+=1
    else:
        bad+=1; rows.append((rel,rc1,rc2,(r2.stdout+r2.stderr).strip()[:120].replace('\n',' | ')))
print('ok',ok,'bad',bad)
for r in rows[:60]: print(r)
