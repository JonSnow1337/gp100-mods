"""`python -m gp100mods edit ...` : try the live-edit protocol from the command line.

Reads (hello, status, patch, names) only read. set/on/off/footswitch/replace change the pedal's working copy of the current preset
(not saved). save and recall are the only ones that matter for what is stored."""
from __future__ import annotations

import argparse
import sys

from . import protocol


def _connect():
    from .. import pedal
    state, text = pedal.status()
    if state not in (pedal.OPENGP100, pedal.OPENGP100_NO_RECOVERY):
        raise SystemExit(f"Not editing: {text}\nLive editing needs a pedal running OpenGP100 (0.3.4 or newer).")
    u = pedal.updater()
    device = u.discover()[0]
    return u, u.Midi(device)


def describe(record: bytes) -> str:
    from .. import pedal
    pedal.updater()
    import user_data_v1
    preset = user_data_v1.decode_preset(record, 0)
    if preset is None:
        return "(not a native OpenGP100 patch)"
    lines = [f'{preset["name"]!r}  tempo {preset["tempo_bpm"]}  level {preset["level"]}']
    for pos, block in enumerate(preset["chain"]):
        params = " ".join(f"{k}={v:g}" for k, v in block["parameters"].items() if v)
        lines.append(f'  {pos}: family {block["family_id"]} effect {block["effect_id"]} '
                     f'{"on " if block["enabled"] else "off"} {params}')
    return "\n".join(lines)


def main(argv=None):
    p = argparse.ArgumentParser(prog="gp100mods edit", description=__doc__.split("\n\n")[0])
    sub = p.add_subparsers(dest="cmd", required=True)
    sub.add_parser("hello")
    sub.add_parser("status")
    sub.add_parser("patch", help="print the current patch")
    n = sub.add_parser("names"); n.add_argument("start", type=int, nargs="?", default=0); n.add_argument("count", type=int, nargs="?", default=8)
    s = sub.add_parser("set", help="set a parameter: BLOCK_ID INDEX VALUE")
    s.add_argument("block", type=int); s.add_argument("index", type=int); s.add_argument("value", type=float)
    for name in ("on", "off"):
        o = sub.add_parser(name); o.add_argument("block", type=int)
    k = sub.add_parser("footswitch", help="what switches a block: BLOCK_ID VALUE (0 none, 1 -, 2 +, 3 both, 4 toe switch)")
    k.add_argument("block", type=int); k.add_argument("value", type=int, choices=range(5))
    r = sub.add_parser("replace", help="change a block's effect: POSITION FAMILY ALGORITHM")
    r.add_argument("position", type=int); r.add_argument("family", type=int); r.add_argument("algorithm", type=int)
    i = sub.add_parser("insert", help="add an effect: POSITION FAMILY ALGORITHM")
    i.add_argument("position", type=int); i.add_argument("family", type=int); i.add_argument("algorithm", type=int)
    d = sub.add_parser("remove", help="remove the effect at POSITION"); d.add_argument("position", type=int)
    m = sub.add_parser("move", help="move an effect: FROM TO"); m.add_argument("source", type=int); m.add_argument("target", type=int)
    f = sub.add_parser("fields", help="rename / set level and tempo: NAME LEVEL TEMPO")
    f.add_argument("name"); f.add_argument("level", type=int); f.add_argument("tempo", type=int)
    sub.add_parser("new", help="make the current slot an empty OpenGP100 patch")
    x = sub.add_parser("exp", help="link the expression pedal: BLOCK_ID INDEX HEEL TOE, or 'clear'")
    x.add_argument("args", nargs="+")
    sub.add_parser("save", help="save the current preset in its own slot (WRITES FLASH)")
    c = sub.add_parser("recall", help="load a stored preset (discards unsaved edits)"); c.add_argument("position", type=int)
    a = p.parse_args(argv)

    u, midi = _connect()
    with midi:
        client = protocol.Client(protocol.MidiTransport(u, midi))
        try:
            if a.cmd == "hello": print(client.hello())
            elif a.cmd == "status": print(client.status())
            elif a.cmd == "patch": print(describe(client.read_patch()))
            elif a.cmd == "names":
                for i, name in enumerate(client.names(a.start, a.count), a.start): print(f"{i:3d} {name}")
            elif a.cmd == "set": print("applied", client.set_param(a.block, a.index, a.value))
            elif a.cmd == "on": client.set_enabled(a.block, True)
            elif a.cmd == "off": client.set_enabled(a.block, False)
            elif a.cmd == "footswitch": client.set_footswitch(a.block, a.value)
            elif a.cmd == "replace": client.replace_block(a.position, a.family, a.algorithm)
            elif a.cmd == "insert": client.insert_block(a.position, a.family, a.algorithm)
            elif a.cmd == "remove": client.remove_block(a.position)
            elif a.cmd == "move": client.move_block(a.source, a.target)
            elif a.cmd == "fields": client.set_fields(a.name, a.level, a.tempo)
            elif a.cmd == "new": client.new_patch()
            elif a.cmd == "exp":
                if a.args == ["clear"]: client.clear_expression()
                else: client.set_expression(int(a.args[0]), int(a.args[1]), float(a.args[2]), float(a.args[3]))
            elif a.cmd == "save": client.save()
            elif a.cmd == "recall": client.recall(a.position)
        except protocol.PedalError as error:
            print(f"The pedal said: {error}", file=sys.stderr)
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
