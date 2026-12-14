import struct
d='./'
x=bytearray(open(d+'patched-ek361w.bin','rb').read())
o=bytes(x)
def bl(src,dst):
    off=(dst-(src+4))>>1
    off&=0x3fffff
    s=(off>>21)&1; i1=(off>>20)&1; i2=(off>>19)&1
    imm10=(off>>11)&0x3ff; imm11=off&0x7ff
    j1=(~(i1^s))&1; j2=(~(i2^s))&1
    h1=0xf000|(s<<10)|imm10; h2=0xd000|(j1<<13)|(j2<<11)|imm11
    return struct.pack('<HH',h1,h2)
def put(a,b,expect=None):
    if expect is not None: assert o[a:a+len(expect)]==expect,(hex(a),o[a:a+len(expect)].hex())
    x[a:a+len(b)]=b
ARR=0x200013b0
# 1 scan limits
put(0x38d8,b'\x15',b'\x0e'); put(0x1a86,b'\x15',b'\x11')
# 2 array pointers
put(0x3b88,struct.pack('<I',ARR),struct.pack('<I',0x20000298)); put(0x1d5c,struct.pack('<I',ARR),struct.pack('<I',0x20000298))
# 3 HID cells
codes=[0x04+i for i in range(26)]+[0x1e+i for i in range(9)]  # a-z,1-9
k=0
for c in range(14,21):
    for b in range(8):
        a=0x66da+c*8+b; assert o[a]==0
        if 1<=b<=5: x[a]=codes[k]; k+=1
assert k==35
# 4 relocated tables
IDX=0x6a40; KM=0x6ba0
assert all(v==0 for v in o[0x6944:0x6c60])
idx=bytearray(o[0x7ba8:0x7ba8+224]); km=bytearray(o[0x7c88:0x7c88+112])
for c in range(14,21):
    for b in range(8):
        if 1<=b<=5: idx+=bytes([c,b])
        else: idx+=bytes([0,0])
    for b in range(8):
        km+=bytes([(b*21+c) if 1<=b<=5 else 0x14])
assert len(idx)==336 and len(km)==168
x[IDX:IDX+336]=idx; x[KM:KM+168]=km
put(0x3774,struct.pack('<I',IDX),struct.pack('<I',0x7ba8)); put(0x3778,struct.pack('<I',KM),struct.pack('<I',0x7c88))
# 5 zero-init trampoline
T=0x6a00
t=bytearray()
t+=struct.pack('<H',0xb500)           # push {lr}
t+=bl(T+2,0x5b28)                      # bl gpio_init
t+=struct.pack('<H',0x4803)           # ldr r0,[pc,#12] -> pool at T+0x14
t+=struct.pack('<HHHHH',0x2100,0x2215,0x3a01,0x5481,0xd1fc)
t+=struct.pack('<H',0xbd00)
t+=struct.pack('<I',ARR)
assert len(t)==0x18 and T+0x14==T+len(t)-4
x[T:T+len(t)]=t
put(0x576,bl(0x576,T),o[0x576:0x57a]); assert o[0x576:0x57a]==bl(0x576,0x5b28)
assert len(x)==65536
open(d+'patched-ek361w-v2.bin','wb').write(x)
diff=[i for i in range(len(x)) if x[i]!=o[i]]
print(len(diff),sorted(set(i//64 for i in diff)))
