"""Exercise the dock, apps and dithering on a private X server."""
import ctypes as C
import ctypes.util
from pathlib import Path
import os, re, subprocess as sp, tempfile, time

def run(*args):
    sp.run(args, check=True)

def wait_for(test):
    for _ in range(150):
        if test():
            return
        time.sleep(.03)
    raise RuntimeError(test.__doc__ or str(test))

def raster():
    src=Path('gray.pgm')
    gray=bytes([8,8,8,8,8,127,255]*2)
    src.write_bytes(b'P5\n7 2\n255\n'+gray)
    for mode,step in [('photo',17),('mono',255)]:
        dest=Path(mode+'.pgm')
        run(binpath/'k-background','--mode',mode,src,'--output',dest)
        expected=[]
        for i,g in enumerate(gray):
            if not i%7: carry=0
            value=g+carry
            nearest=((value+step//2)//step)*step
            carry=value-nearest
            expected.append(nearest)
        assert dest.read_bytes().split(b'255\n')[1]==bytes(expected)
    for i,pattern in enumerate(['White','LtGray','Gray','DkGray','Black']):
        dest=Path('mask-'+pattern+'.pgm')
        run(binpath/'k-background','--pattern',pattern,'--output',dest)
        data=dest.read_bytes().split(b'255\n')[1]
        assert data.count(187)==i*16 and data.count(204)==64-i*16
    run(binpath/'k-background',src,'--mode','ordered','--output','ordered.pgm')
    assert all(v%17==0 and abs(v-y)<17 for v,y in zip(Path('ordered.pgm').read_bytes()[-14:],gray))
    print('Grayscale ramps, five masks, scanline reset, ordered and mono passed')

def library(name):
    file=Path('/opt/X11/lib')/('lib'+name+'.dylib')
    return C.CDLL(str(file) if file.exists() else C.util.find_library(name))
def bind(lib,fn,returns,*args):
    f=getattr(lib,fn);f.restype=returns;f.argtypes=args;return f
def test():
    X=library('X11');T=library('Xtst')
    ptr=C.c_void_p;I=C.c_int;U=C.c_ulong
    display=bind(X,'XOpenDisplay',ptr,C.c_char_p)(None)
    assert display
    root=bind(X,'XDefaultRootWindow',U,ptr)(display)
    motion=bind(T,'XTestFakeMotionEvent',I,ptr,I,I,I,U)
    button=bind(T,'XTestFakeButtonEvent',I,ptr,I,I,U)
    key=bind(T,'XTestFakeKeyEvent',I,ptr,I,I,U)
    lookup=bind(X,'XKeysymToKeycode',I,ptr,U)
    sync=bind(X,'XSync',I,ptr,I)
    image=bind(X,'XGetImage',ptr,ptr,U,I,I,I,I,U,I)
    pixel=bind(X,'XGetPixel',U,ptr,I,I)
    release=bind(X,'XDestroyImage',I,ptr)
    def click(x,y):
        motion(display,0,x,y,0)
        button(display,1,1,0);button(display,1,0,0); sync(display,0); time.sleep(.13)
    def tap(c,ctrl=False):
        code=lookup(display,ord(c) if isinstance(c,str) else c)
        modifier=lookup(display,0xffe3)
        if ctrl:key(display,modifier,1,0)
        key(display,code,1,0);key(display,code,0,0)
        if ctrl:key(display,modifier,0,0)
        sync(display,0)
    def text(s):
        for c in s:tap(c)
    def tree():
        return sp.check_output(['xwininfo','-root','-tree'],text=True)
    def named(title):
        wait_for(lambda:'"'+title in tree())
    def shot(name):
        if capture:
            raw=sp.check_output(['xwd','-root','-silent'])
            sp.run(['ffmpeg','-v','error','-f','image2pipe','-c:v','xwd','-i','-','-frames:v','1','-pix_fmt','rgb24','-y',str(capture/(name+'.png'))],input=raw,check=True)
    named('Project K Dock')
    run(binpath/'k-background','--save','--fg','11','--bg','12','--pattern','Gray')
    im=image(display,root,0,96,8,8,0xffffffff,2)
    assert {pixel(im,x,y) for x in range(8) for y in range(8)}=={0xbbbbbb,0xcccccc}
    release(im)
    click(26,48);named('Terminal');time.sleep(.3)
    text('touch works');tap(0xff0d)
    wait_for(lambda:Path('works').exists())
    text('pwd');tap(0xff0d);time.sleep(.2);shot('terminal')
    click(127,48);named('Clock');shot('clock')
    click(173,48);named('Notes - Untitled')
    def ink_visible():
        im=image(display,root,569,469,3,3,0xffffffff,2)
        black=sum(pixel(im,x,y)==0 for x in range(3) for y in range(3))
        release(im)
        return black>=5
    notes=Path('K Notes')
    motion(display,0,530,470,0);button(display,1,1,0);sync(display,0)
    time.sleep(.06)
    motion(display,0,610,470,0);sync(display,0)
    wait_for(ink_visible)
    button(display,1,0,0);sync(display,0)
    click(614,467)
    wait_for(lambda:any(p.read_bytes().count(b'\nP ')==2 for p in notes.glob('*.enote')))
    tap('z',True);tap('z',True)
    wait_for(lambda:not ink_visible())
    print('Live ink, two-stroke autosave and individual undo passed')
    motion(display,0,530,430,0);button(display,1,1,0)
    for x,y in [(550,450),(585,413),(600,428)]:motion(display,0,x,y,0)
    button(display,1,0,0);sync(display,0);time.sleep(.2)
    text('project k');tap('s',True)
    wait_for(lambda: any(b'project k' in p.read_bytes() and b'\nM ' in p.read_bytes() for p in notes.glob('*.enote')))
    shot('notes')
    click(78,48);named('Files')
    tap('n',True);text('docs');tap(0xff0d)
    wait_for(lambda: Path('docs').is_dir())
    shot('files')
    tap('g');tap('b',True);named('Background')
    shot('background')
    line=next(l for l in tree().splitlines() if '"Background":' in l)
    left,top=map(int,re.search(r'\+(\d+)\+(\d+)$',line.strip()).groups())
    click(left+95,top+316)
    named('Project K Background Preview')
    click(10,105)
    wait_for(lambda:'Project K Background Preview' not in tree())
    tap(0xff1b)
    time.sleep(.2)
    tap('k');tap(0xff0d);time.sleep(.12)
    tap(0xff50);tap(0xff0d)
    wait_for(lambda:tree().count('"Notes - Note')>=2)
    sp.Popen([binpath/'k-background'],stderr=log)
    named('Background')
    time.sleep(.15)
    line=next(l for l in tree().splitlines() if '"Background":' in l)
    left,top=map(int,re.search(r'\+(\d+)\+(\d+)$',line.strip()).groups())
    click(left+25,top+316)
    wait_for(lambda:tree().count('"Files')>=2)
    print('Files reopened the saved note and launched from Background')
    print('Root pixels, dock launch, PTY shell input, clock, ink + text, folder creation and image preview passed')

if __name__=='__main__':
    binpath=Path(__file__).resolve().parent
    capture=Path(os.environ['K_SHOTS']).resolve() if 'K_SHOTS' in os.environ else None
    with tempfile.TemporaryDirectory() as home:
        os.chdir(home)
        os.environ.update(HOME=home,SHELL='/bin/sh',PATH='/opt/X11/bin:'+os.environ['PATH'])
        raster()
        with tempfile.TemporaryFile() as log:
            read,write=os.pipe()
            num=next(i for i in range(171,250) if not Path(f'/tmp/.X11-unix/X{i}').exists() and not Path(f'/tmp/.X{i}-lock').exists())
            server=sp.Popen(['Xvfb',f':{num}','-displayfd',str(write),'-noreset','-nolisten','tcp','-screen','0','1280x800x24'],pass_fds=(write,))
            os.close(write)
            try:
                assert os.read(read,32).strip()==str(num).encode()
                os.environ['DISPLAY']=f':{num}'
                wm=sp.Popen([binpath/'ematewm'],stderr=log)
                try:test()
                finally:
                    wm.terminate();wm.wait(timeout=4)
            finally:
                server.terminate();server.wait(timeout=4)
