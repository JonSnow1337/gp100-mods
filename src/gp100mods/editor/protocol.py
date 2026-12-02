"""Client for the OpenGP100 live-edit SysEx commands (firmware vendor_sysex_og_edit.c).

Wire format: vendor envelope `F0 21 25 7F 47 50 2D 64 <class> <addr:4> <payload> F7`; class 0x11 = read, 0x12 = write.
Payloads are nibble coded. Every reply starts with a status byte (0 = OK).

`Transport` is any object with `exchange(address, message_class, raw) -> raw_reply`; `MidiTransport` is the real one.
Only talk to a pedal whose USB product string is OpenGP100 (see gp100mods.pedal.status()).
"""
from __future__ import annotations

import struct

BASE = 0x4F470000
HELLO, STATUS, READ_PATCH, READ_NAMES = BASE + 0x00, BASE + 0x01, BASE + 0x10, BASE + 0x12
SET_PARAM, SET_ENABLED, REPLACE_BLOCK = BASE + 0x20, BASE + 0x21, BASE + 0x30
SET_FOOTSWITCH = BASE + 0x22
INSERT_BLOCK, REMOVE_BLOCK, MOVE_BLOCK, NEW_PATCH = BASE + 0x31, BASE + 0x32, BASE + 0x33, BASE + 0x34
SET_EXPRESSION, SET_FIELDS = BASE + 0x40, BASE + 0x41
SAVE, SAVE_AS, RECALL = BASE + 0x60, BASE + 0x61, BASE + 0x62
READ, WRITE = 0x11, 0x12
PROTOCOL_VERSION = 5          # the newest this app speaks; the pedal may answer 1 (knobs only), 2 (+ chain, expression),
                              # 3 (+ name, level, tempo), 4 (+ footswitches) or 5 (+ save as)
NAME_BYTES, NAMES_MAX = 12, 8

STATUS_TEXT = {1: "bad request", 2: "this preset is not a native OpenGP100 patch", 3: "no such block",
               4: "no such parameter or bad value", 5: "the pedal does not have enough processing power for that effect in this preset. Remove or change another effect first",
               6: "the pedal does not have enough memory for that effect in this preset. Remove or change another effect first", 7: "a preset holds at most 8 effects", 8: "the pedal refused it"}


class PedalError(Exception):
    def __init__(self, status: int):
        self.status = status
        super().__init__(STATUS_TEXT.get(status, f"error {status}"))


class MidiTransport:
    """Real pedal: `u` is the updater module (gp100mods.pedal.updater()), `midi` an open `u.Midi(device)`."""

    def __init__(self, u, midi, timeout: float = 2.0):
        self.u, self.midi, self.timeout = u, midi, timeout

    def exchange(self, address: int, message_class: int, raw: bytes) -> bytes:
        reply = self.u.vendor_reply(self.midi, address, message_class, self.u.encode(raw), timeout=self.timeout)
        return self.u.decode(reply)


class Client:
    def __init__(self, transport):
        self.t = transport

    def _call(self, address, message_class, raw=b"") -> bytes:
        reply = self.t.exchange(address, message_class, bytes(raw))
        if not reply:
            raise PedalError(1)
        if reply[0] != 0:
            raise PedalError(reply[0])
        return reply[1:]

    def hello(self, cached: bool = False) -> dict:
        if cached and getattr(self, "_hello", None):
            return self._hello
        r = self._call(HELLO, READ)
        version, blocks, chunk, chunks, size = r[0], r[1], r[2], r[3], struct.unpack("<H", r[4:6])[0]
        self._hello = {"protocol": version, "max_blocks": blocks, "chunk_bytes": chunk, "chunks": chunks, "record_bytes": size}
        return self._hello

    def status(self) -> dict:
        r = self._call(STATUS, READ)
        return {"position": struct.unpack("<H", r[0:2])[0], "modified": bool(r[2]),
                "blocks": None if r[3] == 0xFF else r[3]}      # None = not a native patch

    def read_patch(self) -> bytes:
        info = self.hello(cached=True)
        data = bytearray()
        for chunk in range(info["chunks"]):
            r = self._call(READ_PATCH, READ, [chunk])
            if r[0] != chunk:
                raise PedalError(1)
            data += r[1:]
        if len(data) != info["record_bytes"]:
            raise PedalError(1)
        return bytes(data)

    def names(self, start: int = 0, count: int = 99) -> list:
        out = []
        while count > 0:
            n = min(count, NAMES_MAX)
            r = self._call(READ_NAMES, READ, [start, n])
            if r[0] != start or r[1] != n:
                raise PedalError(1)
            for i in range(n):
                out.append(r[2 + i * NAME_BYTES: 2 + (i + 1) * NAME_BYTES].split(b"\0")[0].decode("ascii", "replace"))
            start, count = start + n, count - n
        return out

    def set_param(self, block_id: int, index: int, value: float) -> float:
        """Returns the value the pedal applied (it clamps to the parameter's range)."""
        r = self._call(SET_PARAM, WRITE, bytes([block_id, index]) + struct.pack("<f", value))
        return struct.unpack("<f", r[:4])[0]

    def set_enabled(self, block_id: int, on: bool):
        self._call(SET_ENABLED, WRITE, [block_id, 1 if on else 0])

    def set_footswitch(self, block_id: int, value: int):
        """model.FS_*: none, -, +, both, or the toe switch (only for the block the expression pedal is linked to)."""
        self._call(SET_FOOTSWITCH, WRITE, [block_id, value])

    def replace_block(self, position: int, family: int, algorithm: int):
        self._call(REPLACE_BLOCK, WRITE, bytes([position, family]) + struct.pack("<H", algorithm))

    def insert_block(self, position: int, family: int, algorithm: int):
        self._call(INSERT_BLOCK, WRITE, bytes([position, family]) + struct.pack("<H", algorithm))

    def remove_block(self, position: int):
        self._call(REMOVE_BLOCK, WRITE, [position])

    def move_block(self, source: int, target: int):
        self._call(MOVE_BLOCK, WRITE, [source, target])

    def new_patch(self):
        """Make the current slot an empty OpenGP100 patch (keeps its name and levels)."""
        self._call(NEW_PATCH, WRITE)

    def set_expression(self, block_id: int, index: int, heel: float, toe: float):
        self._call(SET_EXPRESSION, WRITE, bytes([block_id, index]) + struct.pack("<ff", heel, toe))

    def clear_expression(self):
        self._call(SET_EXPRESSION, WRITE, [0xFF])

    def set_fields(self, name: str, level: int, tempo: int):
        """Name (at most 11 printable ASCII characters), level 0-100, tempo 40-250."""
        raw = name.encode("ascii", "replace")
        if len(raw) > NAME_BYTES - 1:
            raise ValueError("a preset name has at most 11 characters")
        self._call(SET_FIELDS, WRITE, raw.ljust(NAME_BYTES, b"\0") + struct.pack("<HH", level, tempo))

    def save(self):
        """Save the current preset into its own slot (the only command that writes flash)."""
        self._call(SAVE, WRITE)

    def save_as(self, slot: int, name: str):
        """Store a copy of the current preset under `name` in another slot (protocol 5). The current preset keeps its name and
        its unsaved changes."""
        raw = name.encode("ascii", "replace")
        if not raw or len(raw) > NAME_BYTES - 1:
            raise ValueError("a preset name has 1 to 11 characters")
        self._call(SAVE_AS, WRITE, bytes([slot]) + raw.ljust(NAME_BYTES, b"\0"))

    def recall(self, position: int):
        """Load a stored preset; with the current position this discards unsaved edits."""
        self._call(RECALL, WRITE, [position])
