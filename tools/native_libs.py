"""Builds the app's own compiled libraries when their C sources changed: for everybody who starts the app from the source, and for the packaged app.

    python tools/native_libs.py [--zig] [--force]        --zig: with zig (pip install ziglang), where there is no C compiler

A new library goes into LIBRARIES; nothing else has to know about it."""
import hashlib
import json
import os
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / "src"))
STAMPS = REPO / "build" / f"native_libs-{sys.platform}.json"      # what each library was built from


def effect_engine(out, zig):
    from gp100mods.fxbuilder import audition
    audition.build(out, "zig" if zig else None)


def libraries():
    """name: (the file, how to build it, folders and files it is made from)"""
    from gp100mods.fxbuilder import audition
    here = REPO / "src/gp100mods/fxbuilder"
    return {"effect engine and loops": (here / "native" / audition.LIBNAME, effect_engine,
                                        [here / "native", here / "audition.py", REPO / "firmware/opengp100/sources"])}


def fingerprint(places) -> str:
    """By content, not by time: copying files between computers keeps old times."""
    total = hashlib.sha256()
    for place in places:
        files = [place] if place.is_file() else sorted(p for p in place.rglob("*") if p.suffix in (".c", ".h") and "tests" not in p.relative_to(place).parts)
        for file in files:
            total.update(file.relative_to(REPO).as_posix().encode() + b"\0" + file.read_bytes())
    return total.hexdigest()


def main() -> int:
    zig, force = "--zig" in sys.argv, "--force" in sys.argv
    try:
        stamps = json.loads(STAMPS.read_text())
    except (OSError, ValueError):
        stamps = {}
    bad = 0
    for name, (file, build, places) in libraries().items():
        now = fingerprint(places)
        if not force and file.exists() and stamps.get(name) == now:
            continue
        print(f"Building a library ({name})...", flush=True)
        new = STAMPS.parent / "native" / file.name             # a compiler leaves more files beside it
        try:
            new.parent.mkdir(parents=True, exist_ok=True)
            build(new, zig)
            os.replace(new, file)                              # a failed build leaves the old one
        except Exception as e:                                 # noqa: BLE001
            print(f"That did not work: {e}\n{getattr(e, 'stderr', '') or ''}", file=sys.stderr, flush=True)
            bad = 1
            continue
        stamps[name] = now
        STAMPS.write_text(json.dumps(stamps))
    return bad


if __name__ == "__main__":
    sys.exit(main())
