# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      run.py
#       Purpose :   Check the memory, programs, picture, interrupts, sums, timers, serial port, pads and sound
#       Date :      26th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       python3 run.py              It needs nothing else : its programs are made here.
#       python3 run.py <directory>  Then run every .xex there too, and see which draw something.
#
# *******************************************************************************************
# *******************************************************************************************

import glob,os,random,re,socket,struct,subprocess,sys,tempfile,time

HERE = os.path.dirname(os.path.abspath(__file__))
PROGRAM = os.path.join(HERE,"../../../build/x65")
CODE = 0x0400
WIDTH,HEIGHT = 384,240
wrong = 0
random.seed(65816)

def Check(name,ok,why = ""):
    global wrong
    wrong += not ok
    print("{0:<62} {1} {2}".format(name,"ok" if ok else "WRONG","" if ok else why))

# *******************************************************************************************
#
#                                       Making programs
#
# *******************************************************************************************

def Part(start,data):
    return struct.pack("<HH",start,start + len(data) - 1) + bytes(data)

def Store(*pairs):                                                              # lda #value : sta address
    return b"".join(bytes([ 0xA9,v & 0xFF,0x8D,a & 0xFF,a >> 8 ]) for a,v in pairs)

def Word(address,value):
    return [ (address,value & 0xFF),(address + 1,value >> 8) ]

def Copy(source,to):                                                            # lda source : sta to
    return bytes([ 0xAD,source & 0xFF,source >> 8,0x8D,to & 0xFF,to >> 8 ])

START = bytes([ 0x78,0x18,0xFB,0xE2,0x30 ])                                     # sei : clc : xce : sep #$30

#
#       A program : the code, then it stays where it is. The NMI and IRQ handlers are at 0300 and 0340.
#
def Program(code,parts = [],nmi = b"\x40",irq = b"\x40",end = None):
    code = START + code
    here = CODE + len(code)
    code += bytes([ 0x4C,here & 0xFF,here >> 8 ]) if end is None else end
    vectors = struct.pack("<HHHHHHHHHHHH",*([ 0x300,0,0x340 ] + [ 0 ] * 5 + [ 0x300,CODE,0x340,0 ])) # FFEA to FFFF, with 2 to spare
    return b"\xFF\xFF" + Part(CODE,code) + Part(0x300,nmi) + Part(0x340,irq) + b"".join(parts) + Part(0xFFEA,vectors[:22])

def Run(work,program,frames,*options):
    dump,shot,sound,name = [ os.path.join(work,n) for n in ("dump","shot","sound","t.xex") ]
    open(name,"wb").write(program)
    done = subprocess.run([PROGRAM,"-storage",work,"-headless","-speed","0","-frames",str(frames),"-start","/t.xex","-dump",dump,"-screenshot",shot,"-samples",sound,*options],
                          stdout = subprocess.PIPE,stderr = subprocess.STDOUT)
    if done.returncode != 0: raise SystemExit("It failed : " + done.stdout.decode())
    data = open(shot,"rb").read()
    return open(dump,"rb").read(),data[data.index(b"255\n") + 4:],open(sound,"rb").read(),done.stdout

def Row(picture,y):                                                             # A row of the X65's pixels
    line = picture[(y * 3 + 1) * 1280 * 3:][:1280 * 3]
    return [ tuple(line[(64 + x * 3 + 1) * 3:][:3]) for x in range(WIDTH) ]

def Palette():
    text = open(os.path.join(HERE,"../../components/x65/src/x65_palette.c")).read()
    return [ (int(c[:2],16),int(c[2:4],16),int(c[4:],16)) for c in re.findall(r"0x([0-9A-F]{6})",text) ]

PALETTE = Palette()

# *******************************************************************************************
#
#                                         The picture
#
# *******************************************************************************************

LIST,SCREEN,INK,PAPER,GLYPHS = 0x2000,0x3000,0x8000,0x9000,0xA000

#
#       Show rows of a mode on plane 0. The registers are the plane's 16.
#
def Show(work,mode,registers,rows,parts,scans,more = b""):
    display = bytes([ 0xF3 ]) + b"".join(struct.pack("<H",s) for s in scans) + bytes([ mode ]) * rows + bytes([ 0x82,LIST & 0xFF,LIST >> 8 ])
    code = Store((0xFF32,7),(0xFF31,0),*Word(0xFF38,LIST),*[ (0xFF40 + i,v) for i,v in enumerate(registers) ],(0xFF30,1)) + more
    return Run(work,Program(code,[ Part(LIST,display) ] + parts),4)[1]

def Same(name,picture,wanted):
    for y,row in enumerate(wanted):
        got = Row(picture,y)
        if got != row:
            x = [ a == b for a,b in zip(got,row) ].index(False)
            return Check(name,False,"row {0}, pixel {1} : {2}, not {3}".format(y,x,got[x],row[x]))
    Check(name,True)

def Bytes(n): return bytes(random.randrange(256) for _ in range(n))

COLOURS = [ 0x23,0x95,0xC4,0x6E,0x07,0x3B,0xD1,0x58 ]
SCANS = (SCREEN,INK,PAPER,GLYPHS)

def Bitmaps(work):
    for depth in (1,2,3,4):
        for wide in (1,2):
            across = WIDTH // wide
            stride = across * depth // 8 if depth != 3 else across // 4 * 3
            data = Bytes(stride * 20);wanted = []
            for y in range(20):
                line = data[y * stride:][:stride];row = []
                for x in range(across):
                    if depth == 3: v = int.from_bytes(line[x // 4 * 3:][:3],"big") >> (18 - x % 4 * 6) & 7
                    else: v = line[x * depth // 8] >> (8 - depth - x * depth % 8) & ((1 << depth) - 1)
                    row += [ PALETTE[COLOURS[v & 7] ^ (4 if v & 8 else 0)] ] * wide
                wanted.append(row)
            picture = Show(work,0x09,[ (depth - 1) << 6 | (0x10 if wide == 2 else 0),0,0,0,0,0,0,0 ] + COLOURS,20,[ Part(SCREEN,data) ],SCANS)
            Same("MODE1 : {0} bits a pixel, {1} wide".format(depth,wide),picture,wanted)

def Cells(work):
    text,ink,paper,glyphs = Bytes(48 * 4),Bytes(48 * 4),Bytes(48 * 4),Bytes(2048)
    parts = [ Part(SCREEN,text),Part(INK,ink),Part(PAPER,paper),Part(GLYPHS,glyphs) ]
    wanted = [ [ PALETTE[COLOURS[glyphs[text[y // 8 * 48 + x // 8] * 8 + y % 8] >> (7 - x % 8) & 1]] for x in range(WIDTH) ] for y in range(32) ]
    Same("MODE0 : text",Show(work,0x08,[ 0,0,7,0,0,0,0,0 ] + COLOURS,4,parts,SCANS),wanted)
    def Attribute(bits):
        return [ [ PALETTE[(ink if bits(y,x // 8) >> (7 - x % 8) & 1 else paper)[y // 8 * 48 + x // 8]] for x in range(WIDTH) ] for y in range(32) ]
    Same("MODE2 : text, with two colours a character",Show(work,0x0A,[ 0,0,7,0,0,0,0,0 ] + COLOURS,4,parts,SCANS),Attribute(lambda y,c : glyphs[text[y // 8 * 48 + c] * 8 + y % 8]))
    data = Bytes(48 * 32)
    parts[0] = Part(SCREEN,data)
    Same("MODE3 : a bitmap, with two colours a cell",Show(work,0x0B,[ 0,0,7,0,0,0,0,0 ] + COLOURS,4,parts,SCANS),Attribute(lambda y,c : data[y // 8 * 384 + c * 8 + y % 8]))
    four = lambda y,x : (PALETTE[COLOURS[0]],PALETTE[paper[y // 8 * 96 + x // 4]],PALETTE[ink[y // 8 * 96 + x // 4]],PALETTE[COLOURS[1]])
    ink,paper,data = Bytes(96 * 4),Bytes(96 * 4),Bytes(96 * 32)
    wanted = [ [ four(y,x)[data[y // 8 * 768 + x // 4 * 8 + y % 8] >> (6 - x % 4 * 2) & 3] for x in range(WIDTH) ] for y in range(32) ]
    Same("MODE3 : multicolour",Show(work,0x2B,[ 0,0,7,0,0,0,0,0 ] + COLOURS,4,[ Part(SCREEN,data),Part(INK,ink),Part(PAPER,paper) ],SCANS),wanted)
    border = [ [ PALETTE[7] if x < 32 or x >= WIDTH - 32 else c for x,c in enumerate(row) ] for row in
               [ [ PALETTE[7] ] * 32 + [ PALETTE[COLOURS[glyphs[text[y // 8 * 40 + x // 8] * 8 + y % 8] >> (7 - x % 8) & 1]] for x in range(320) ] + [ PALETTE[7] ] * 32 for y in range(32) ] ]
    Same("Borders of 4 columns",Show(work,0x08,[ 0,4,7,0,0,0,0,0 ] + COLOURS,4,[ Part(SCREEN,text),Part(GLYPHS,glyphs) ],SCANS),border)

def HoldAndModify(work):
    data = Bytes(288 * 30);wanted = []
    for y in range(30):
        colour = PALETTE[COLOURS[0]];row = []
        for x in range(WIDTH):
            c = int.from_bytes(data[y * 288 + x // 4 * 3:][:3],"big") >> (18 - x % 4 * 6) & 63
            base = PALETTE[COLOURS[c & 7]]
            if c < 8: colour = base
            elif c < 16: colour = tuple((a >> 1) + (b >> 1) for a,b in zip(colour,base))
            else:
                change = ((c & 15 ^ 8) - 8) * 8
                colour = tuple((v + change & 255) if i == (c >> 4) - 1 else v for i,v in enumerate(colour))
            row.append(colour)
        wanted.append(row)
    Same("MODE6 : HAM, in colours that aren't in the palette",Show(work,0x0E,[ 0,0,0,0,0,0,0,0 ] + COLOURS,30,[ Part(SCREEN,data) ],SCANS),wanted)

def Affine(work):
    texture = Bytes(64 * 64)
    for name,du,dv,dx,dy in (("as it is",256,0,0,256),("turned and shrunk",300,-120,120,300)):
        u,v = 0x523,-0x9C0
        wanted = [ [ PALETTE[texture[((v + x * dv + y * dy >> 8) % 64) * 64 + (u + x * du + y * dx >> 8) % 64]] for x in range(WIDTH) ] for y in range(40) ]
        registers = [ 0,0,39,0x55 ] + [ b for w in (u,v,du,dv,dx,dy) for b in struct.pack("<H",w & 0xFFFF) ]
        Same("MODE7 : a texture, " + name,Show(work,0x0F,registers,1,[ Part(SCREEN,texture) ],SCANS),wanted)

def Sprites(work):
    table = b"";wanted = [ [ PALETTE[7] ] * WIDTH for _ in range(HEIGHT) ];shapes = b"";shared = COLOURS
    sprites = []
    for i in range(8):
        columns,depth,double,mirrorX,mirrorY,lines = i % 3 + 1,i % 4 + 1,i & 1,i >> 1 & 1,i >> 2 & 1,10 + i
        x,y,colours = -5 + i * 50,3 + i * 5,[ 0x11 * i + c * 9 & 0xFF for c in range(4) ]
        data = Bytes(columns * depth * lines)
        table += struct.pack("<hhHBB4BHH",x,y,lines,columns - 1 | double << 3 | depth - 1 << 4 | mirrorX << 6 | mirrorY << 7,0,*colours,SCREEN + len(shapes),0)
        sprites.append((x,y,lines,columns,depth,double,mirrorX,mirrorY,colours,data));shapes += data
    for x,y,lines,columns,depth,double,mirrorX,mirrorY,colours,data in reversed(sprites): # The first is in front
        for row in range(lines):
            line = data[(lines - 1 - row if mirrorY else row) * columns * depth:][:columns * depth]
            for p in range(columns * 8):
                v = int.from_bytes(line,"big") >> (len(line) * 8 - depth * (p + 1)) & ((1 << depth) - 1)
                if v == 0: continue
                colour = colours[v] if v < 4 else shared[v - 4] if v < 12 else colours[v - 12] ^ 4
                at = x + (columns * 8 - 1 - p if mirrorX else p) * (2 if double else 1)
                for k in range(2 if double else 1):
                    if 0 <= at + k < WIDTH: wanted[y + row][at + k] = PALETTE[colour]
    code = Store((0xFF32,7),(0xFF31,0),*Word(0xFF38,LIST),(0xFF40,0xFF),(0xFF41,0),(0xFF42,0),(0xFF43,0),*[ (0xFF48 + i,c) for i,c in enumerate(shared) ],(0xFF30,0x11))
    picture = Run(work,Program(code,[ Part(LIST,table),Part(SCREEN,shapes) ]),4)[1]
    Same("Eight sprites : every depth, wide, mirrored, and which is in front",picture,wanted[:60])

# *******************************************************************************************
#
#                                   Programs, and the rest
#
# *******************************************************************************************

def Memory(work):
    out = 0x5000
    code = b"".join(bytes([ 0xAF,0x34,0x12,bank,0x8D,out + i & 0xFF,out >> 8 ]) for i,bank in enumerate((0,1,0x7F,0xFF))) # lda bank:1234 : sta out
    code += bytes([ 0xA9,0x77,0x8F,0x00,0x80,0x42,0xAF,0x00,0x80,0x42,0x8D,0x04,0x50 ]) # sta 42:8000 and back
    parts = [ Part(0xFC00,b"A program about nothing") ]
    for bank in (0,1,0x7F,0xFF): parts += [ Part(0xFFFE,[ bank ]),Part(0x1234,[ bank ^ 0x5A ]) ]
    dump = Run(work,Program(code,parts + [ Part(0xFFFE,[ 0 ]) ]),3)[0]
    Check("A program with parts in four banks",list(dump[out:out + 5]) == [ 0x5A,0x5B,0x25,0xA5,0x77 ],dump[out:out + 5].hex())
    open(os.path.join(work,"bad.xex"),"wb").write(b"\xFF\xFF" + Part(0x1000,b"abc"))
    Check("One without a reset vector isn't a program",subprocess.run([PROGRAM,"-storage",work,"-headless","-frames","2","-start","/bad.xex"],capture_output = True).returncode != 0)

def Sums(work):
    out,sums,code = 0x5000,[],b""
    for a,b in [ (1234,567),(65535,65535),(40000,7),(0x8000,3),(100,0),(12345,1) ]:
        code += Store(*Word(0xFFC0,a),*Word(0xFFC2,b)) + b"".join(Copy(0xFFC4 + i,out + len(sums) * 6 + i) for i in range(6))
        signed = a - 65536 if a > 32767 else a
        sums.append((a * b,(int(abs(signed) / b) * (1 if signed >= 0 else -1) & 0xFFFF) if b else 0xFFFF))
    dump = Run(work,Program(code),3)[0]
    got = [ struct.unpack("<IH",dump[out + i * 6:][:6]) for i in range(len(sums)) ]
    Check("It multiplies and divides",got == sums,"{0}, not {1}".format(got,sums))

def Interrupts(work):
    count,rasters = 0x5000,0x5010
    # The NMI : count each kind, and keep where a raster one was. Then it is over.
    nmi = b"\x48" + b"".join(bytes([ 0xAD,0x1B,0xFF,0x29,bit,0xF0,3,0xEE,count + i & 0xFF,count >> 8 ]) for i,bit in enumerate((0x80,0x40,0x20)))
    nmi += bytes([ 0xAD,0x1B,0xFF,0x29,0x20,0xF0,6 ]) + Copy(0xFF10,rasters) + b"\xA9\xFF\x8D\x1B\xFF\x68\x40"
    display = bytes([ 0x70,0x88,0x70,0x88,0x08,0x82,LIST & 0xFF,LIST >> 8 ])      # Two rows with an interrupt, and one without
    code = Store((0xFF40,0),(0xFF42,7),*Word(0xFF38,LIST),*Word(0xFF18,123),(0xFF1A,0xE0),(0xFF30,1))
    dump = Run(work,Program(code,[ Part(LIST,display) ],nmi = nmi),61)[0]
    vbi,dli,rsi = dump[count:count + 3]
    Check("The interrupts of the blank, the display list and a line",60 <= vbi <= 62 and 2 * vbi - 3 <= dli <= 2 * vbi + 3 and abs(rsi - vbi) <= 1,"{0} {1} {2}".format(vbi,dli,rsi))
    Check("The line's is at its line",dump[rasters] == 123,str(dump[rasters]))

def Timers(work):
    count = 0x5000
    irq = b"\x48\xAD\x9D\xFF\xEE\x00\x50\xD0\x03\xEE\x01\x50\x68\x40"             # Its flags are read, so it is over : count
    code = Store(*Word(0xFF98,999),(0xFF9D,0x81),(0xFF9E,0x11)) + b"\x58"         # Every 1000us
    dump = Run(work,Program(code,irq = irq),120)[0]
    got = dump[count] | dump[count + 1] << 8
    Check("A timer interrupts 1000 times a second",2010 <= got <= 2020,str(got))
    code = Store(*Word(0xFF98,99),*Word(0xFF9A,9),(0xFF9D,0x82),(0xFF9E,0x11),(0xFF9F,0x51)) + b"\x58" # The second counts the first's
    dump = Run(work,Program(code,irq = irq),120)[0]
    got = dump[count] | dump[count + 1] << 8
    Check("One timer counts another",2010 <= got <= 2020,str(got))
    # A loop of an increment and a branch, 9 cycles, with a little more every 256th
    dump = Run(work,Program(b"",end = bytes([ 0xEE,0x00,0x50,0xD0,0xFB,0xEE,0x01,0x50,0xD0,0xF6,0xEE,0x02,0x50,0x80,0xF1 ])),60)[0]
    loops = int.from_bytes(dump[count:count + 3],"little")
    Check("The processor is 3.14MHz",abs(loops * (9 + 8 / 256) / 3140000 - 1) < 0.03,"{0:.3f}MHz".format(loops * (9 + 8 / 256) / 1e6))
    clock = int.from_bytes(dump[0xFFCA:0xFFD0],"little")
    Check("Its clock has microseconds",0.99e6 < clock < 1.03e6,str(clock))

def Serial(work):
    say = b"".join(Store((0xFFE1,c)) for c in b"Hello\r\n")
    echo = bytes([ 0xAD,0xE0,0xFF,0x29,0x40,0xF0,0xF9,0xAD,0xE1,0xFF,0x49,0x20,0x8D,0xE1,0xFF,0x80,0xEF ]) # Each back, in the other case
    text = Run(work,Program(say,end = echo),10,"-type","abcXYZ")[3]
    Check("Its serial port",b"Hello\r\nABCxyz" in text,repr(text))

def Characters(work):
    code = Store(*[ (0xFFF2,b) for b in (0,0x60,0x00,437 >> 8,437 & 0xFF) ],(0xFFF0,0x10)) + Copy(0xFFF3,0x5000) + Store((0xFFF0,0x99)) + Copy(0xFFF3,0x5001) + Copy(0xFFF0,0x5002)
    dump = Run(work,Program(code),3)[0]
    Check("The firmware gives its characters",dump[0x5000] == 0 and dump[0x6000 + 65 * 8:][:7] != bytes(7) and dump[0x6000 + 193 * 8:][:8] == bytes(b ^ 255 for b in dump[0x6000 + 65 * 8:][:8]))
    Check("and says when it hasn't a call",dump[0x5001] == 1 and dump[0x5002] == 22,dump[0x5000:0x5003].hex())

def Sound(work):
    for frequency,hertz in ((7382,440.0),(14764,880.0)):
        sgu = [ (0xFEFF,0xFF),(0xFEE0,128),(0xFEFF,0),(0xFEC0,1),(0xFEC2,0xF0),(0xFEC3,0x0F),(0xFEC7,0xF0) ]
        sgu += [ (0xFEE0,frequency & 255),(0xFEE1,frequency >> 8),(0xFEE2,0x40),(0xFEE4,3) ]
        got = Hertz(Run(work,Program(Store(*sgu)),90)[2])
        Check("The SGU-1 plays {0:.0f}Hz".format(hertz),abs(got - hertz) < 1.5,"{0:.1f}Hz".format(got))
    got = Hertz(Run(work,Program(Store((0xFFA8,0),(0xFFA9,0x80),(0xFFAA,128))),90)[2])
    Check("The buzzer",abs(got - 20 * 1000 ** (0x8000 / 65535)) < 3,"{0:.1f}Hz".format(got))

def Hertz(sound,skip = 0.5):
    left = struct.unpack("<{0}h".format(len(sound) // 2),sound)[::2][int(skip * 48000):]
    middle = (max(left) + min(left)) / 2
    ups = [ i for i in range(1,len(left)) if left[i - 1] < middle <= left[i] ]
    return 48000 * (len(ups) - 1) / (ups[-1] - ups[0]) if len(ups) > 1 else 0

#
#       Pads and keys, and control.py's commands
#
def Pads(work):
    code = b"".join(Store((0xFFB0,select)) + b"".join(Copy(0xFFB0 + i,0x5000 + n * 16 + i) for i in range(16)) for n,select in enumerate((0x02,0x12,0x22,0x32,0x00,0x10)))
    loop = CODE + len(START)
    open(os.path.join(work,"t.xex"),"wb").write(Program(code,end = bytes([ 0x4C,loop & 0xFF,loop >> 8 ])))
    with socket.socket() as s: s.bind(("localhost",0));port = s.getsockname()[1]
    p = subprocess.Popen([PROGRAM,"-storage",work,"-headless","-start","/t.xex","-control",str(port)],stdout = subprocess.DEVNULL,stderr = subprocess.DEVNULL)
    def Control(*words):
        return subprocess.run([sys.executable,os.path.join(HERE,"../../scripts/control.py"),"--port","tcp:localhost:{0}".format(port),*words],capture_output = True,text = True).stdout
    try:
        for _ in range(50):
            try: socket.create_connection(("localhost",port),timeout = 1).close();break
            except OSError: time.sleep(0.1)
        time.sleep(0.3)
        sys.path.insert(0,os.path.join(HERE,"../../scripts"))
        import control
        link = control.Link("tcp:localhost:{0}".format(port))
        def Now(): time.sleep(0.08);return control.ReadMemory(link,0x5000,96)
        ok = True
        for i in range(4):
            for name,byte,bit in (("up",0,0),("down",0,1),("left",0,2),("right",0,3),("a",2,0),("b",2,1),("x",2,3),("y",2,4),("l",2,6),("r",2,7),("select",3,2),("start",3,3)):
                link.Command("JOYSTICK",str(i),"{0:X}".format(control.JOYSTICK[name]))
                m = Now();mine = m[i * 16 + 16:][:4] if i < 3 else m[0:4]        # (The fourth is seen in all of them together.)
                ok &= mine[byte] & (0x7F if byte == 0 else 0xFF) == 1 << bit and m[byte] & 1 << bit != 0 and mine[0] & 0x80 != 0
            link.Command("JOYSTICK",str(i),"0")
        Check("Every button of four gamepads",ok)
        link.Command("KEYS","2","04");m = Now()                                  # Shift and A
        Check("The keyboard's bits",m[0x40] == 0x10 and m[0x50 + (0xE1 >> 3) - 16] == 2,m[0x40:0x60].hex())
        link.Command("KEYS","0");m = Now()
        Check("and that no key is down",m[0x40] == 1 and not any(m[0x41:0x60]),m[0x40:0x60].hex())
        link.Close()
        Check("control.py says what program is in",Control("program").strip() == "/t.xex")
    finally:
        p.terminate();p.wait()

# *******************************************************************************************

if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as work:
        for test in (Memory,Sums,Interrupts,Timers,Serial,Characters,Bitmaps,Cells,HoldAndModify,Affine,Sprites,Sound,Pads): test(work)
        for name in sorted(glob.glob(os.path.join(sys.argv[1],"*.xex"))) if len(sys.argv) > 1 else []:
            picture = Run(work,open(name,"rb").read(),900)[1]
            print("{0:<62} {1}".format(os.path.basename(name),"it draws" if len(set(picture[i:i + 3] for i in range(0,len(picture),999))) > 1 else "nothing"))
    print("{0} wrong".format(wrong))
    sys.exit(wrong != 0)
