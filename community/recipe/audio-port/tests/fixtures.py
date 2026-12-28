from pathlib import Path
import array,struct,math,sys
W=Path(sys.argv[1]);W.mkdir(parents=True,exist_ok=True);(W/'sd').mkdir(exist_ok=True)
n=300*588;samples=array.array('h');sec=bytes(2352)
for i in range(n):samples.extend([round(10000*math.sin(2*math.pi*431*i/44100)),round(7000*math.sin(2*math.pi*887*i/44100))])
pcm=samples.tobytes();(W/'expected.pcm').write_bytes(pcm);(W/'disc.bin').write_bytes(bytes([172])*2352*2+sec*2+pcm)
(W/'second.bin').write_bytes(sec*8)
(W/'mix.cue').write_text('FILE "disc.bin" BINARY\nTRACK 01 MODE1/2352\nINDEX 01 00:00:00\nTRACK 02 AUDIO\nINDEX 00 00:00:02\nINDEX 01 00:00:04\nFILE "second.bin" BINARY\nTRACK 03 AUDIO\nINDEX 01 00:00:00\n')
(W/'bad.cue').write_text('FILE "../secret.bin" BINARY\nTRACK 01 AUDIO\nINDEX 01 00:00:00\n')
h=2448*4; data=bytearray(); samples.byteswap(); raw=samples.tobytes()
# Data is separate and padded to 4 sectors; audio starts with 2 stored pregap sectors.
for i in range(4):data+=bytes([0x78])*2448
for i in range(304):data+=(raw[(i-2)*2352:(i-1)*2352] if 2<=i<302 else sec)+bytes(96)
nh=len(data)//h; meta=124+4*nh
records=['TRACK:1 TYPE:MODE1_RAW SUBTYPE:NONE FRAMES:4 PREGAP:0 PGTYPE:MODE1 PGSUB:NONE POSTGAP:0','TRACK:2 TYPE:AUDIO SUBTYPE:NONE FRAMES:302 PREGAP:2 PGTYPE:VAUDIO PGSUB:NONE POSTGAP:0']
header=bytearray(b'MComprHD'+struct.pack('>II',124,5)+bytes(16)+struct.pack('>QQQII',len(data),124,meta,h,2448)+bytes(60)); header+=b''.join(struct.pack('>I',i+1) for i in range(nh))
for i,s in enumerate(records):
 b=s.encode()+b'\0';header+=struct.pack('>4sIQ',b'CHT2',len(b),len(header)+16+len(b) if i==0 else 0)+b
(W/'cd.chd').write_bytes(header+bytes(h-len(header))+data)
