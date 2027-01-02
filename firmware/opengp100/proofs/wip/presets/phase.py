# phase.py GROUP NAME SECONDS [cbmc options]: build, then the time of every phase and where symex is
import sys, os, subprocess, time, collections
from pathlib import Path; sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'cbmc')); os.environ["C_INCLUDE_PATH"] = "/usr/include/newlib"
import messages, presets
messages.OUT = presets.OUT; messages.MEMORY = 1_800_000_000
key = (sys.argv[1], sys.argv[2]); unwind, swaps, small, *more = presets.PROOFS[key]
t0 = time.time(); prog = presets.build(presets.TREE / presets.SOURCES, "phase", *key, swaps, small)
print(f"build {time.time()-t0:.0f}s")
opts = sys.argv[4].split() if len(sys.argv) > 4 else (more[0] if more else [])
p = subprocess.Popen(["timeout", sys.argv[3], "stdbuf", "-oL", str(presets.BIN/"cbmc"), str(prog), "--function", f"proof_{key[1]}", "--unwind", str(unwind), "--unwinding-assertions", "--object-bits", "9", "--slice-formula", "--verbosity", "9", *opts], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, preexec_fn=messages.limit)
t0 = time.time(); loops = collections.Counter(); last = ""
for line in p.stdout:
    if "nwinding loop" in line or "nwinding recursion" in line:
        loops[line.split("loop ")[-1].split(" ")[0]] += 1; last = line.strip()[:110]
    elif line.startswith("Runtime") or "variables" in line or "VERIFICATION" in line or ("FAILURE" in line and "REACH" not in line): print(f"{time.time()-t0:5.1f}  {line.strip()[:170]}", flush=True)
print("loops", loops.most_common(8)); print("last", last)
