import struct
d='../sfc-extra/'
def bl(src,dst):
    off=(dst-(src+4))>>1
    s=(off>>23)&1; i1=(off>>22)&1; i2=(off>>21)&1
    j1=(~(i1^s))&1; j2=(~(i2^s))&1
    hi=0xF000|(s<<10)|((off>>11)&0x3FF)
    lo=0xD000|(j1<<13)|(j2<<11)|(off&0x7FF)
    return struct.pack('<HH',hi,lo)
def build(name,port,bit,extra=True):
    b=bytearray(open(d+'patched-ek361w-v3.bin','rb').read())
    assert b[0x3B54:0x3B58]==bytes.fromhex('204610bd')
    assert all(x==0 for x in b[0x6C50:0x6C70])
    sh=31-bit
    code=struct.pack('<HHHHHHHH',0x4803,0x6800,0x0000|(sh<<6)|(0<<3)|0,0x0800|(31<<6)|(0<<3)|0,0x4304,0x4620,0xBD10,0)+struct.pack('<I',port)
    b[0x6C50:0x6C50+len(code)]=code
    b[0x3B54:0x3B58]=bl(0x3B54,0x6C50)
    if extra:
        for c,h in ((14,0x46),(15,0x47),(16,0x48)):
            assert b[0x66DA+c*8]==0; b[0x66DA+c*8]=h
    open(d+name,'wb').write(b)
    a=open(d+'patched-ek361w-v3.bin','rb').read()
    print(name,sorted({i//64 for i in range(len(a)) if a[i]!=b[i]}))
build('patched-ek361w-v4.bin',0x40048000,15)
build('patched-ek361w-v4b.bin',0x4004A000,12,False)
