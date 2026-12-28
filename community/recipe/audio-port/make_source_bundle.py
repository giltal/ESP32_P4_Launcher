#!/usr/bin/env python3
"""Rebuild the exact, redistributable source-only dependency bundle from pinned releases."""
import hashlib, io, json, tarfile, sys
from pathlib import Path, PurePosixPath

HERE = Path(__file__).resolve().parent
LOCK = json.loads((HERE/"dependencies.json").read_text())
CACHE = Path(sys.argv[1])
DEST = Path(sys.argv[2]) if len(sys.argv) > 2 else HERE/"corresponding-source.tar.xz"

def select(top, path):
    p=PurePosixPath(path)
    name=p.name
    if len(p.parts)==1:
        return name.startswith(("COPYING","README","AUTHORS","LICENSE","CHANGE")) or name=="CMakeLists.txt" or name=="configure.ac" or name.endswith((".pc.in",".cmake.in",".h.in"))
    wanted={
        "libcdio-2.1.0":("include/","lib/driver/sector.c","lib/driver/cdio_assert.h","lib/driver/portable.h"),
        "libcdio-paranoia-10.2+2.0.2":("include/","lib/paranoia/","lib/cdda_interface/smallft.h"),
        "shine-3.1.1":("src/lib/",),
        "libogg-1.3.5":("cmake/","include/","src/","win32/"),
        "libvorbis-1.3.7":("cmake/","include/","lib/","win32/"),
        "flac-1.4.3":("cmake/","include/","src/CMakeLists.txt","src/libFLAC/","src/share/","microbench/"),
    }[top]
    return path.startswith(wanted) and (name=="CMakeLists.txt" or name.startswith(("COPYING","LICENSE","README")) or name.lower().endswith((".c",".cpp",".h",".hpp",".s",".asm",".inc",".def",".rc",".cmake",".cmake.in",".pc.in",".h.in",".c.in",".cc")))

members={}
for arc,(url,expected) in LOCK.items():
    f=CACHE/arc
    with f.open("rb") as r: assert hashlib.file_digest(r,"sha256").hexdigest()==expected, arc
    top=arc.split(".tar.",1)[0]
    with tarfile.open(f) as tar:
        for obj in tar:
            if not obj.isfile(): continue
            path=PurePosixPath(obj.name)
            assert path.parts[0]==top and not path.is_absolute() and ".." not in path.parts
            rel="/".join(path.parts[1:])
            if not select(top,rel):continue
            raw=tar.extractfile(obj).read()
            assert b"\0" not in raw, f"Refuse non-source payload: {path}"
            members[str(path)]=raw
with tarfile.open(DEST,"w:xz",preset=9,format=tarfile.GNU_FORMAT) as out:
    for name, data in sorted(members.items()):
        b=tarfile.TarInfo(name);b.mode=0o644;b.size=len(data);b.mtime=0;b.uid=b.gid=0
        out.addfile(b,io.BytesIO(data))
print(f"{len(members)} upstream source/notice/build files; {DEST.stat().st_size} compressed bytes")
print(hashlib.sha256(DEST.read_bytes()).hexdigest(), DEST.name)
