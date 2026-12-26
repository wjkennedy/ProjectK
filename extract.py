import zlib, pathlib
s=pathlib.Path('../assets/rom-assets/session.lcd').read_bytes()
d=zlib.decompress(s[4416:])
def frame(i):
    k=int.from_bytes(s[2*i:2*i+2],'big')*76800
    return unpack(d[k:k+76800])
def unpack(b):
    return bytes(17*int(c,16) for c in b.hex())
def pgm(name,b):
    pathlib.Path(name+'.pgm').write_bytes(b'P5\n480 320\n255\n'+b)

def crop(b,x,y,w,h):
    return b''.join(b[j*480+x:j*480+x+w] for j in range(y,y+h))

if __name__ == '__main__':
    import sys
    if len(sys.argv)>1:
        raw=pathlib.Path(sys.argv[1]).read_bytes()
        assert len(raw)==150*76800
        pathlib.Path('keyboard.gray').write_bytes(crop(unpack(raw[-76800:]),63,168,353,133))
    b=frame(0)
    pgm('0',b)
    with open('sprites.h','w') as out:
        def sprite(name,w,data):
            assert len(data)%w==0 and all(p%17==0 for p in data)
            print(f'static const Sprite {name} = {{{w},{len(data)//w},(const unsigned char[]){{',file=out)
            pixels=data+bytes(len(data)%2)
            for j in range(0,len(pixels),48):
                print(','.join(str(a//17*16+c//17) for a,c in zip(pixels[j:j+48:2],pixels[j+1:j+48:2]))+',',file=out)
            print('}};',file=out)
        for name,x,y,w,h in [('tab',370,0,110,15),('page',0,21,17,15),
                             ('actions',444,21,36,15),('caret',3,62,9,10),
                             ('buttons',0,302,115,18),('closebox',458,302,22,18)]:
            p=bytearray(crop(b,x,y,w,h))
            if name=='tab':
                for j in range(4,15): p[j*w+24:j*w+98]=bytes([255])*74
            sprite(name,w,p)
        sprite('keyboard',353,pathlib.Path('keyboard.gray').read_bytes())
