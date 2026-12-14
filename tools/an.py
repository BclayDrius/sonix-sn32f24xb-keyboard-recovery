import re,struct,sys
n=sys.argv[1]
x=open(f'./donor-{n}.bin','rb').read()
L=[]
for l in open(f'{n}.dis'):
    m=re.match(r'\s*([0-9a-f]+):\s+((?:[0-9a-f]{4} ?)+)\s+(.*)',l)
    if m: L.append((int(m.group(1),16),m.group(3)))
bases={0x40044000:'P0',0x40046000:'P1',0x40048000:'P2',0x4004a000:'P3'}
reg={}
for a,t in L:
    m=re.match(r'ldr\s+(r\d), \[pc, #0x([0-9a-f]+)\]',t)
    if m:
        t_=((a+4)&~3)+int(m.group(2),16)
        v=struct.unpack_from('<I',x,t_)[0]
        reg[m.group(1)]=(v,a); continue
    m=re.match(r'(ldr|str|ldrb|ldrh)\s+(r\d), \[(r\d)(?:, #0x([0-9a-f]+))?\]',t)
    if m and m.group(3) in reg and reg[m.group(3)][0] in bases and a-reg[m.group(3)][1]<24:
        off=int(m.group(4) or '0',16)
        print(hex(a),m.group(1),bases[reg[m.group(3)][0]],hex(off), {0:'MODE',4:'CFG',8:'DATA',0x24:'BSET',0x28:'BCLR'}.get(off,''))
