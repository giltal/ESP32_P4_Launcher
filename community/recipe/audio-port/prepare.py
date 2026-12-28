"""Prepare portable upstream SOURCE, never a host binary. Supports completely offline builds."""
from __future__ import annotations
import hashlib, json, os, subprocess, sys, tarfile, tempfile
from pathlib import Path, PurePosixPath

HERE = Path(__file__).resolve().parent
APP = HERE.parent
ROOT = APP.parents[1]
BUILD = ROOT / "build/community/recipe/audio-deps"
SRC = BUILD / "src"
LOCK = json.loads((HERE / "dependencies.json").read_text())

def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()

def bundled_sources():
    """Use source audited at release time; a normal build requires no codec download."""
    archive = HERE / "corresponding-source.tar.xz"
    sha = (HERE / "corresponding-source.sha256").read_text().split()[0]
    if digest(archive) != sha:
        raise SystemExit("Corresponding-source integrity check failed: no build.")
    SRC.mkdir(parents=True, exist_ok=True)
    tops = {name.split(".tar.", 1)[0] for name in LOCK}
    stamp = SRC / ".recipe-source-bundle"
    if stamp.exists() and stamp.read_text().strip() == sha:
        return
    if any((SRC / sub).exists() for sub in tops):
        raise SystemExit(f"Unexpected existing dependency tree in {SRC}; move it aside before rebuilding.")
    with tempfile.TemporaryDirectory(prefix=".sources-",dir=SRC) as stage:
        with tarfile.open(archive,"r:xz") as tar:
            files=[]
            for obj in tar:
                path=PurePosixPath(obj.name)
                if not obj.isfile() or path.is_absolute() or ".." in path.parts or not path.parts or path.parts[0] not in tops:
                    raise SystemExit("Unexpected entry in corresponding-source bundle")
                files.append(obj)
            tar.extractall(stage,members=files,filter="data")
        for sub in sorted(tops): (Path(stage)/sub).rename(SRC/sub)
    stamp.write_text(sha+"\n")


def ensure():
    bundled_sources()
    (BUILD / "temp").mkdir(exist_ok=True)
    env = dict(os.environ, TMPDIR=str(BUILD/"temp"), PYTHONDONTWRITEBYTECODE="1")
    for tool in ("prepare-native.py","apply-ports.py","build-codecs.sh","native-deps.py","guard-libs.py"):
        cmd = ["bash"] if tool.endswith(".sh") else [sys.executable, "-B"]
        subprocess.run([*cmd,HERE/"tools"/tool], env=env, check=True)

if __name__ == "__main__":
    ensure()
