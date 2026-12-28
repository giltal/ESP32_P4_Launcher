import sys,subprocess as sp,struct,math,json
from pathlib import Path
d=Path(sys.argv[1]);pcm=(d/'expected.pcm').read_bytes()
files=sorted((d/'sd/roms/pax/audio').rglob('track*'))
assert len(files)==10,(len(files),files)
for f in files:
 probe=json.loads(sp.check_output(['ffprobe','-v','error','-show_streams','-of','json',f]))['streams'][0]
 assert probe['sample_rate']=='44100' and probe['channels']==2,(f,probe)
 out=sp.check_output(['ffmpeg','-hide_banner','-v','error','-i',f,'-f','s16le','-acodec','pcm_s16le','-'])
 expect=pcm if f.stem=='track02' else bytes(8*2352)
 if f.suffix in ('.wav','.flac'):assert out==expect,(f,len(out),len(expect),out[:16],expect[:16])
 elif f.suffix=='.ogg':
  # FFmpeg output from a very short single-page Ogg may include codec tail;
  # the EOS granule and an independent, granule-aware decoder must agree exactly.
  import re
  sf=sp.check_output(['sndfile-info',f],text=True)
  assert int(re.search(r'Frames\s+: (\d+)',sf).group(1))==len(expect)//4
  assert int(probe['duration_ts'])==len(expect)//4
  assert abs(len(out)-len(expect))<=1024*4,(f,len(out),len(expect))
 else:assert abs(len(out)-len(expect))<=2*1152*4,(f,len(out),len(expect))
 if f.suffix in ('.mp3','.ogg') and f.stem=='track02':
  a=struct.unpack('<%dh'%(len(out)//2),out); n=min(len(a)//2,26000)-3000
  def amp(ch,hz):return abs(sum(a[2*(i+2000)+ch]*complex(math.cos(2*math.pi*hz*i/44100),math.sin(2*math.pi*hz*i/44100)) for i in range(n)))/n
  if f.suffix=='.mp3':
   # This decoder's MP3 synthesis latency is ~1057 samples. Check the final
   # 128 original samples are actually present, not cut by the frame boundary.
   orig=struct.unpack('<%dh'%(len(expect)//2),expect)
   for ch in (0,1):
    oo=[orig[i] for i in range(len(orig)-256+ch,len(orig),2)]
    def corr(lag):
     yy=[a[i] for i in range(len(orig)-256+2*lag+ch,len(orig)+2*lag,2)]
     return sum(x*y for x,y in zip(oo,yy))/(sum(x*x for x in oo)*sum(y*y for y in yy))**.5
    assert max(corr(x) for x in range(1053,1062))>.95,f
  assert amp(0,431)>1000 and amp(1,887)>700 and amp(0,431)>5*amp(0,887) and amp(1,887)>5*amp(1,431),f
 print(f.parent.name,f.name,probe['codec_name'],len(out)//4,'samples/channel')
assert (d/'sd/roms/example/music/level-one.ogg').read_bytes() == next(d.rglob('track02.ogg')).read_bytes()
assert (d/'sd/roms/example/music/end.wav').read_bytes() == next(d.rglob('track03.wav')).read_bytes()
assert list(d.rglob('*.part'))==[d/'exclusive.part'] and (d/'exclusive.part').read_bytes()==b'keep'  and not any((d/f).exists() for f in ('data.wav','cancel.wav','fail.wav'))
print('PASS: FFmpeg independently decoded all 10 results; WAV/FLAC bit exact; no partial/failed outputs.')
