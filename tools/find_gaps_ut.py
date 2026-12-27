#!/usr/bin/env python3
"""Lists pointers into code that gen_syms_ut.py didn't make a function. "address in" entries and long runs from one table
are mostly chance and switch cases, a single "data" pointer into the middle of a function is a missing one."""
import sys,struct; import gen_syms_ut as g
rom,boot,code,ovl=g.load('build/gen/ut_decompressed.z64'); g.analyze(boot,code,ovl)
secs=[boot,code]+ovl
def tabwords(s):
    t=set()
    for b,n in s.tables.items(): t|={b+4*i for i in range(n)}
    return t
miss={}
def cand(s,t,why):
    if s.vram<=t<s.end and t&3==0 and t not in s.funcs:
        if any(a<=t<b for a,b in g.CODE_BLOBS+g.BOOT_BLOBS): return
        miss.setdefault((s.name,t),[]).append(why)
stat=[boot,code]
for s in stat:
    tw=tabwords(s)
    for i in range((s.text)//4,len(s.words)):
        a=s.vram+4*i
        if a in tw: continue
        for q in stat: cand(q,s.words[i],'data %08X'%a)
for o in ovl:
    tw=tabwords(o)
    raw_end=o.start+o.total; hdr=raw_end-struct.unpack_from('>I',rom,raw_end-4)[0]
    text,data,ro,bss,n=struct.unpack_from('>5I',rom,hdr)
    for x in struct.unpack_from(f'>{n}I',rom,hdr+20):
        if (x>>24)&0x3F==2 and x>>30 in(2,3):
            v=o.vram+(text if x>>30==2 else text+data)+(x&0xFFFFFF)
            if v not in tw: cand(o,o.w(v),'%s %08X'%('data' if x>>30==2 else 'rodata',v))
    for i in range(text//4,(text+data+ro)//4):
        for q in stat: cand(q,o.words[i],'%s %08X'%(o.name,o.vram+4*i))
for s in secs:
    for t in s.ptrs:
        for q in stat: cand(q,t,'address in '+s.name)
import collections
print(len(miss))
for (n,t),w in sorted(miss.items(),key=lambda x:(x[0][0],x[0][1])):
    s=[x for x in secs if x.name==n][0]; import bisect
    o=sorted(s.funcs); a=o[bisect.bisect_right(o,t)-1]
    prev=[s.w(t-8),s.w(t-4)]; k='after jr ra' if prev[0]==0x03E00008 else 'after j' if prev[0]>>26==2 else 'after nop' if prev[1]==0 else 'MID'
    print(n,'%08X inside %08X'%(t,a),k,'%08X'%s.w(t),w[:3],len(w))
