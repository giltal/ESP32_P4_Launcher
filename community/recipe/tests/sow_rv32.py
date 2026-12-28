#!/usr/bin/env python3
"""Link exact final PAPP2 ARJ machine-code objects and run them under QEMU RV32.
Needs the built Recipe PAPP2 (including recipe.map), QEMU user ISA, ESP-IDF
RISC-V cross compiler, and an independent arj compressor (PATH or RECIPE_ARJ).
The only test payload is synthetic deterministic data. Outputs stay in build.
"""
from pathlib import Path
import os, tempfile, subprocess as sp, shutil, random, hashlib, struct

APP=Path(__file__).resolve().parents[1];ROOT=APP.parents[1]
BUILD=ROOT/"build/community/recipe";TEST=ROOT/"build/sow-rv32"
TEST.mkdir(parents=True,exist_ok=True)
d=Path(tempfile.mkdtemp(prefix="run-",dir=TEST));tmp=d/"temp";tmp.mkdir()
env=dict(os.environ,TMPDIR=str(tmp))
arj=env.get("RECIPE_ARJ") or shutil.which("arj")
if not arj: raise SystemExit("Set RECIPE_ARJ to an independent ARJ compressor")
compiler=Path(env["RECIPE_RISCV_GCC"]) if "RECIPE_RISCV_GCC" in env else sorted((Path.home()/".espressif/tools/riscv32-esp-elf").glob("*/riscv32-esp-elf/bin/riscv32-esp-elf-gcc"))[-1]
loaded=[Path(line[5:]) for line in (BUILD/"recipe.map").read_text().splitlines() if line.startswith("LOAD ") and line.endswith(".o")]
objs=[next(p for p in loaded if p.name.endswith("_"+n+".o")) for n in ("arj_extract","arj_decode")]
for p in objs: print("exact packaged object",p,hashlib.sha256(p.read_bytes()).hexdigest(),flush=True)
rng=random.Random(4242);pattern=bytes(rng.randrange(256) for _ in range(8192))
data=b"".join((pattern if j%3 else pattern[::-1])+bytes([j])*512+b"Synthetic ARJ RV32 test only"*37 for j in range(200))
source=d/"SYNTHETIC.BIN";source.write_bytes(data)
for method in range(5):
    # ARJ defaults to .arj on append; rename to the user-visible SOW filename.
    p=d/f"m{method}.arj"
    sp.run([arj,"a","-e","-i","-y",f"-m{method}",p,source.name],cwd=d,env=env,check=True,stdout=sp.DEVNULL,timeout=30)
    payload=p.read_bytes()
    pos=0;first=True;methods=set()
    while pos+4<=len(payload):
        sig,n=struct.unpack_from("<HH",payload,pos);assert sig==0xea60
        if not n:break
        h=payload[pos+4:pos+4+n];pos+=4+n+4
        while True:
            ext=struct.unpack_from("<H",payload,pos)[0];pos+=2
            if not ext:break
            pos+=ext+4
        if first:first=False
        else:methods.add(h[5]);pos+=struct.unpack_from("<I",h,12)[0]
    assert method in methods,(method,methods)
    p.rename(d/f"m{method}.sow")
elf=d/"sow.elf"
sp.run([compiler,"-march=rv32imafc_zicsr_zifencei","-mabi=ilp32f","-mcmodel=medany","-ffunction-sections","-fdata-sections","-Os","-nostartfiles","-static","-Wl,--gc-sections,--no-relax,-e,_start","-I"+str(APP/"src"),APP/"tests/sow_rv32.c",*objs,"-Wl,--start-group","-lc","-lm","-lgcc","-Wl,--end-group","-o",elf],check=True,env=env,timeout=45)
sp.run(["qemu-riscv32",elf],cwd=d,check=True,env=env,timeout=120)
for method in range(5): assert (d/f"m{method}.out").read_bytes()==data,method
assert not list(d.glob("*.arj-tmp"))
print(f"PASS all 5 independently encoded methods: {len(data)} output bytes × five, each byte identical. {d}",flush=True)
