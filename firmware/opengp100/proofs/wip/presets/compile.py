# compile.py GROUP...: only the compiler's opinion on a group, no solver
import sys, os, subprocess
from pathlib import Path; sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'cbmc')); import messages, presets
messages.OUT = presets.OUT; real = messages.tool
def show(*c, **k):
    r = subprocess.run([str(x) for x in c], capture_output=True, text=True, **k)
    if r.returncode: print("\n".join(l for l in (r.stderr + r.stdout).splitlines() if "error" in l)[:3000]); raise SystemExit
    return r
messages.tool = show
for g in sys.argv[1:]:
    key = next(k for k in presets.PROOFS if k[0] == g); u, swaps, small, *m = presets.PROOFS[key]
    try: presets.build(presets.TREE / presets.SOURCES, "compile", *key, [], small); print(g, "ok")
    except RuntimeError as e: print(g, str(e)[:600])
