"""Exercise the dock, apps and dithering on a private X server."""
import ctypes as C
import ctypes.util
from pathlib import Path
import os, re, subprocess as sp, sys, tempfile, time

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
        def settled():
            before = next((line for line in tree().splitlines() if '"'+title in line), None)
            if not before:
                return False
            # The WM maps and slides the frame before it hands input to the client.
            time.sleep(.12)
            return before in tree().splitlines()
        wait_for(settled)
    def shot(name):
        if capture:
            raw=sp.check_output(['xwd','-root','-silent'])
            sp.run(['ffmpeg','-v','error','-f','image2pipe','-c:v','xwd','-i','-','-frames:v','1','-pix_fmt','rgb24','-y',str(capture/(name+'.png'))],input=raw,check=True)
    def origin(title):
        line=next(l for l in tree().splitlines() if '"'+title in l)
        return tuple(map(int,re.search(r'\+(\d+)\+(\d+)$',line.strip()).groups()))
    def draw(points):
        for i,(x,y) in enumerate(points):
            motion(display,0,left+x,top+y,0)
            if not i:button(display,1,1,0)
            sync(display,0);time.sleep(1/24)  # Match recorded pen sample cadence.
        button(display,1,0,0)
        sync(display,0)
    named('Project K Dock')
    if mcp_demo:
        # Only the disposable test HOME records helper output. A live install
        # sends the result directly back to the Assist window.
        helper=Path('.config/project-k/assist')
        helper.parent.mkdir(parents=True)
        helper.write_text('#!/bin/sh\nset -eu\ncat > request.txt\n"$K_MCP_DEMO" < request.txt > reply.tmp\n'
                          'cat reply.tmp\nmv reply.tmp reply\n')
        helper.chmod(0o700)
        def window_shot(title, name):
            if capture:
                raw=sp.check_output(['xwd','-silent','-name',title])
                sp.run(['ffmpeg','-v','error','-f','image2pipe','-c:v','xwd','-i','-',
                        '-frames:v','1','-pix_fmt','rgb24','-y',str(capture/(name+'.png'))],
                       input=raw,check=True)
        click(173,48);named('Notes - Untitled')
        left,top=origin('Notes - Untitled')
        phrase='project k can count these eight words locally'
        text(phrase);tap(0xff0d);text('this line stays in notes')
        tap('s',True)
        wait_for(lambda:any(b'this line stays in notes' in p.read_bytes()
                            for p in Path('K Notes').glob('*.enote')))
        draw([(7,55),(410,55)])
        time.sleep(.15)
        window_shot(next(re.search(r'"(Notes - [^"]+)"',l)[1] for l in tree().splitlines()
                         if '"Notes - ' in l),'selection')
        click(left+570,top+403);named('Assist')
        ax,ay=origin('Assist')
        time.sleep(.2)
        window_shot('Assist','preview')
        assert not Path('request.txt').exists()
        click(ax+458,ay+300)
        for _ in range(450):
            if Path('reply').exists():
                break
            time.sleep(.1)
        assert Path('request.txt').read_bytes()==phrase.encode()
        output=Path('reply').read_text()
        assert f'notes   /   {len(phrase)} bytes' in output
        assert 'PASS   7 recursive calls + config   /   8 words' in output
        assert 'CONFIG read' in output
        assert output.count('2 words')==4 and output.count('4 words')==2
        assert 'matches byte for byte' in output
        time.sleep(.35)
        window_shot('Assist','result')
        print(output)
        tap(0xff1b)
        wait_for(lambda:'"Assist"' not in tree())
        return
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
    wait_for(lambda:any(p.read_bytes().count(b'<polyline ')==2 for p in notes.glob('*.enote')))
    tap('z',True);tap('z',True)
    wait_for(lambda:not ink_visible())
    print('Live ink, two-stroke autosave and individual undo passed')
    left,top=origin('Notes - Note')
    doc=next(notes.glob('*.enote'))
    def saved(count):
        tap('s',True)
        wait_for(lambda:doc.read_bytes().count(b'<polyline ')==count)
    pts=[]
    for event in (binpath/'recognition/fixtures/smile.txt').read_text().splitlines():
        frame,cmd,*xy=event.split()
        if int(frame)>152:break
        if cmd=='down':pts.append(tuple(map(int,xy)))
        else:
            draw(pts)
            pts=[]
            if frame=='92':saved(4)
    saved(0)
    tap('z',True);saved(4)
    for i in range(4):tap('z',True)
    saved(0)
    print('Recorded scrub erased the face, saved and restored all four strokes')
    motion(display,0,530,430,0);button(display,1,1,0)
    for x,y in [(550,450),(585,413),(600,428)]:motion(display,0,x,y,0)
    button(display,1,0,0);sync(display,0);time.sleep(.2)
    text('project k');tap('s',True)
    wait_for(lambda: any(b'project k' in p.read_bytes() and b'<polyline ' in p.read_bytes() for p in notes.glob('*.enote')))
    shot('notes')
    helper=Path('.config/project-k/assist')
    helper.parent.mkdir(parents=True)
    helper.write_text('#!/bin/sh\n{ echo "$K_ASSIST_SOURCE"; cat; } > "$HOME/assist-data"\necho Done\n')
    helper.chmod(0o700)
    data=Path('assist-data')
    tap(0xff0d);text('private')
    draw([(7,55),(115,55)])
    click(left+570,top+403)
    named('Assist')
    time.sleep(.15)
    ax,ay=origin('Assist')
    shot('assist')
    assert not data.exists()
    click(ax+458,ay+300)
    wait_for(lambda:data.exists() and data.read_bytes()==b'notes\nproject k')
    tap(0xff1b)
    wait_for(lambda:'"Assist"' not in tree())
    print('Assist sent only the highlighted text after confirmation')
    click(left+18,top+403)
    draw([(6,50),(105,52),(6,54),(105,56),(6,58),(105,60),(6,62)])
    tap('s',True)
    wait_for(lambda:b'project k' not in doc.read_bytes())
    tap('z',True);tap('s',True)
    wait_for(lambda:b'project k' in doc.read_bytes())
    for _ in 'private':tap('z',True)
    tap('s',True)
    wait_for(lambda:b'private' not in doc.read_bytes())
    print('Text scrub and undo passed')
    # Own a temporary clipboard and respond to Assist's UTF8_STRING request.
    atom=bind(X,'XInternAtom',U,ptr,C.c_char_p,I)
    clip=atom(display,b'CLIPBOARD',0)
    owner=bind(X,'XCreateSimpleWindow',U,ptr,U,I,I,I,I,I,U,U)(display,root,0,0,1,1,0,0,0)
    bind(X,'XSetSelectionOwner',I,ptr,U,U,U)(display,clip,owner,0)
    sync(display,0)
    tap(0xffc7) # F10
    named('Assist')
    event=(U*24)()
    wait_for(lambda:bind(X,'XCheckTypedEvent',I,ptr,I,ptr)(display,30,event))
    requestor,selection,target,prop,stamp=event[5:10]
    assert selection==clip and target==atom(display,b'UTF8_STRING',0)
    sample=b'$(touch unsafe)\nsecond line'
    bind(X,'XChangeProperty',I,ptr,U,U,U,I,I,C.c_char_p,I)(display,requestor,prop,target,8,0,sample,len(sample))
    reply=(U*24)(31,0,1,display,requestor,selection,target,prop,stamp)
    bind(X,'XSendEvent',I,ptr,U,I,U,ptr)(display,requestor,0,0,reply)
    sync(display,0);time.sleep(.15)
    ax,ay=origin('Assist')
    assert data.read_bytes()==b'notes\nproject k'
    click(ax+458,ay+300)
    wait_for(lambda:data.read_bytes()==b'clipboard\n'+sample)
    assert not Path('unsafe').exists()
    tap(0xff1b)
    wait_for(lambda:'"Assist"' not in tree())
    print('Assist clipboard text passed verbatim')


    click(78,48);named('Files')
    tap('n',True);text('docs');tap(0xff0d)
    wait_for(lambda: Path('docs').is_dir())
    shot('files')
    fx,fy=origin('Files')
    motion(display,0,fx+500,fy+365,0)
    button(display,3,1,0);button(display,3,0,0);sync(display,0);time.sleep(.15)
    before=data.read_bytes()
    click(fx+420,fy+362);named('Assist')
    ax,ay=origin('Assist')
    time.sleep(.15)
    assert data.read_bytes()==before
    click(ax+458,ay+300)
    wait_for(lambda:data.read_bytes().startswith(b'files\nSelected path\n'))
    context=data.read_text()
    assert str(Path('docs').resolve()) in context and 'Directory' in context
    tap(0xff1b);wait_for(lambda:'"Assist"' not in tree())
    print('Files context menu, Assist preview and selected directory metadata passed')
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
    # Open a legacy file, add shapes in Notes and read back the actual SVG.
    import math
    import xml.etree.ElementTree as ET
    sample=Path('Shapes.enote')
    sample.write_text('ENOTE 1\nT 0 8 # Geometry\nT 2 42 **Shapes** and freehand ink\nP 3 120\nM 20 122\n')
    def open_sample():
        proc=sp.Popen([binpath/'k-notes',sample.resolve()],stderr=log)
        named('Notes - Shapes.enote')
        time.sleep(.12)
        return proc
    proc=open_sample()
    left,top=origin('Notes - Shapes.enote')
    click(left+150,top+403)
    loop=[(round(95+40*math.cos(i*math.pi/12)),round(180+41*math.sin(i*math.pi/12))) for i in range(25)]
    draw(loop)
    tap('s',True)
    wait_for(lambda:b'<circle ' in sample.read_bytes())
    tap('z',True);tap('s',True)
    wait_for(lambda:sample.read_bytes().count(b'<polyline ')==2)
    tap('z',True)
    # Four separate sides, opposite edges first, reversed bottom and left.
    for side in [[(60,140),(141,142)],[(142,220),(59,222)],
                 [(60,219),(61,142)],[(140,141),(141,221)]]:
        draw(side)
    tap('s',True)
    wait_for(lambda:b'<rect ' in sample.read_bytes())
    assert b'<line ' not in sample.read_bytes()
    tap('z',True);tap('s',True)
    wait_for(lambda:sample.read_bytes().count(b'<line ')==3)
    assert sample.read_bytes().count(b'<polyline ')==2
    for _ in range(7):tap('z',True)
    draw(loop)
    draw([(161,142),(241,144),(241,222),(160,221),(161,143)])
    draw([(275,220),(323,141),(373,220),(275,220)])
    draw([(round(469+61*math.cos(i*math.pi/12)),round(180+34*math.sin(i*math.pi/12))) for i in range(25)])
    draw([(53,260),(250,262),(530,259)])
    draw([(190,313),(240,283),(290,328),(340,284)])
    tap('s',True)
    wait_for(lambda:b'<ellipse ' in sample.read_bytes() and sample.read_bytes().count(b'<polyline ')==2)
    original=sample.read_text()
    assert '\n# Geometry\n\n**Shapes** and freehand ink\n' in original
    svg=original[original.index('<svg '):]
    tags=[el.tag.split('}')[-1] for el in ET.fromstring(svg)]
    assert tags==['polyline','circle','rect','polygon','ellipse','line','polyline'],tags
    circle,box=list(ET.fromstring(svg))[1:3]
    assert int(box.get('width'))==int(box.get('height'))==2*int(circle.get('r'))
    assert int(box.get('y'))==int(circle.get('cy'))-int(circle.get('r'))
    if capture:
        (capture/'Shapes.enote').write_text(original)
        raw=sp.check_output(['xwd','-silent','-name','Notes - Shapes.enote'])
        run_capture=['ffmpeg','-v','error','-f','image2pipe','-c:v','xwd','-i','-','-frames:v','1','-pix_fmt','rgb24','-y',str(capture/'shapes.png')]
        sp.run(run_capture,input=raw,check=True)
    proc.terminate();proc.wait(timeout=3)
    wait_for(lambda:'"Notes - Shapes.enote"' not in tree())
    proc=open_sample()
    tap(0xff57);text('x');tap('s',True)
    wait_for(lambda:'# Geometryx' in sample.read_text())
    assert sample.read_text().split('<svg ',1)[1]==svg.split('<svg ',1)[1]
    proc.terminate();proc.wait(timeout=3)
    click(322,48);named('Extras')
    ex,ey=origin('Extras');click(ex+40,ey+10);named('Cards')
    time.sleep(.15)
    x,y=origin('Cards')
    click(x+249,y+69) # 16 MiB
    click(x+145,y+96) # two stores
    click(x+330,y+157)
    click(x+56,y+230) # manual mounting for the second store
    click(x+433,y+341)
    image_file=Path('K Cards/Card-16M-2.ata')
    wait_for(image_file.exists)
    info=sp.check_output([binpath/'k-cards','--inspect',image_file],text=True)
    assert '2 stores' in info and 'manual' in info and 'auto' in info
    if capture:
        raw=sp.check_output(['xwd','-silent','-name','Cards'])
        sp.run(['ffmpeg','-v','error','-f','image2pipe','-c:v','xwd','-i','-','-frames:v','1','-pix_fmt','rgb24','-y',str(capture/'cards.png')],input=raw,check=True)
    click(x+50,y+341)
    time.sleep(.25)
    tap(0xff50);tap(0xff0d)
    wait_for(lambda:tree().count('"Cards"')>=2)
    print('Cards dock, build, per-store flags and Files association passed')
    print('Shapes, undo, Markdown, legacy migration and SVG round trip passed')
    print('Files reopened the saved note and launched from Background')
    print('Root pixels, dock launch, PTY shell input, clock, ink + text, folder creation and image preview passed')

if __name__=='__main__':
    binpath=Path(__file__).resolve().parent
    mcp_demo=os.environ.get('K_MCP_DEMO') if '--mcp' in sys.argv else None
    if '--mcp' in sys.argv and not mcp_demo:
        mcp_demo=Path.home()/'.local/share/project-k/assist-mcp'
    if mcp_demo:
        os.environ['K_MCP_DEMO']=str(Path(mcp_demo).resolve(strict=True))
    capture=Path(os.environ['K_SHOTS']).resolve() if 'K_SHOTS' in os.environ else None
    with tempfile.TemporaryDirectory() as home:
        os.chdir(home)
        os.environ.pop("K_ASSIST",None)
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
