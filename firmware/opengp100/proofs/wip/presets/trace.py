# trace.py GROUP NAME TEXT [filter...]: the counterexample of one failed check: harness variables only
import sys, json, subprocess, re
from pathlib import Path
from pathlib import Path; sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'cbmc'))
import messages, presets, os
os.environ["C_INCLUDE_PATH"]="/usr/include/newlib"
src = presets.TREE / presets.SOURCES
messages.OUT = presets.OUT
key = (sys.argv[1], sys.argv[2]); unwind, swaps, small, *more = presets.PROOFS[key]
prog = presets.build(src, "trace", *key, swaps, small)
base = [str(presets.BIN/"cbmc"), str(prog), "--function", f"proof_{key[1]}", "--unwind", str(unwind), "--unwinding-assertions", "--object-bits", "9", *(more[0] if more else [])]
props = subprocess.run(base + ["--show-properties", "--json-ui"], capture_output=True, text=True, preexec_fn=messages.limit)
names = [p["name"] for part in json.loads(props.stdout) for p in part.get("properties", []) if sys.argv[3] in p["description"]]
print(names)
run = subprocess.run(base + ["--slice-formula", "--trace", "--compact-trace", *sum((["--property", n] for n in names[:1]), [])], capture_output=True, text=True, timeout=100, preexec_fn=messages.limit)
text = run.stdout[run.stdout.find("Trace for"):]
(presets.OUT / "wip/trace.txt").write_text(text)
print(text[:200]); print("\n".join([l for l in text.splitlines() if re.search(sys.argv[4] if len(sys.argv) > 4 else ".", l)][:120]))
