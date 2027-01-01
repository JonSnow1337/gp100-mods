"""The pedal's storage for loops over USB (edit protocol 17, firmware app/loop_storage.h). The transfers are generators: each step is a few
messages and yields (done, all), so the Editor's thread can do other things between them; the result is the generator's return value."""
from __future__ import annotations

import struct
import zlib
from dataclasses import dataclass

from gp100mods.loops import BLOCK_BYTES, BLOCK_FRAMES, Info

from .protocol import BASE, READ, WRITE, PedalError, nibble

INFO, ENTRY, READ_DATA, BEGIN, DATA, COMMIT, DELETE, CANCEL = (BASE + 0x200 + n for n in range(8))
GET, GET_DATA, GET_END, SAVE, LOAD = (BASE + 0x208 + n for n in range(5))
PIECE = 224                                  # bytes in a message
SECTOR = 4096
TYPE_LOOP = 1
IDLE, SAVING, LOADING, RECEIVING = range(4)  # "job"
SAVED, LOADED, DELETED, CANCELLED, FULL, CHANGED, DAMAGED, FAILED, NO_LOOP = range(1, 10)      # "result" of the last job
REJECTED, NO_ROOM = 8, 7                     # PedalError.status


@dataclass(frozen=True)
class Entry:
    id: int
    type: int
    name: str
    length: int
    crc: int
    sectors: int
    info: Info


def pack7(data: bytes) -> bytes:
    out = bytearray()
    for at in range(0, len(data), 7):
        part = data[at:at + 7]
        out.append(sum((b >> 7) << i for i, b in enumerate(part)))
        out += bytes(b & 0x7F for b in part)
    return bytes(out)


def unpack7(data: bytes) -> bytes:
    out = bytearray()
    for at in range(0, len(data), 8):
        top = data[at]
        out += bytes(b | (top >> i & 1) << 7 for i, b in enumerate(data[at + 1:at + 8]))
    return bytes(out)


def _ask(client, address, kind, raw=b"", data=b"", size=None) -> tuple[bytes, bytes]:
    """(reply behind the status, data). size: bytes of the reply before its data."""
    reply = client.t.raw_exchange(address, kind, nibble(raw) + pack7(data))
    head = reply if size is None else reply[:2 * (size + 1)]
    if len(head) < 2 or len(head) % 2:
        raise PedalError(1)
    told = bytes(a << 4 | b for a, b in zip(head[::2], head[1::2]))
    if told[0]:
        raise PedalError(told[0])
    if size is not None and len(told) != size + 1:
        raise PedalError(1)
    return told[1:], unpack7(reply[len(head):])


def status(client) -> dict:
    r, _ = _ask(client, INFO, READ, size=12)
    layout, sectors, free, count, most, job, percent, result, changes = struct.unpack("<BHH5BH", r)
    return {"sectors": sectors, "free": free, "count": count, "most": most, "job": job, "percent": percent, "result": result, "changes": changes}


def room(state: dict, channels: int) -> int:
    """Frames of one more loop that fit."""
    return 0 if state["count"] >= state["most"] else max(0, state["free"] - 1) * SECTOR // (BLOCK_BYTES * channels) * BLOCK_FRAMES


def entries(client) -> list:
    """All of them, oldest first, also those that are no loops."""
    out = []
    for index in range(status(client)["count"]):
        r, _ = _ask(client, ENTRY, READ, [index], size=72)
        at, kind, id_, length, crc, sectors = struct.unpack_from("<BBIIIH", r)
        if at != index:
            raise PedalError(1)
        out.append(Entry(id_, kind, r[16:40].split(b"\0")[0].decode("ascii", "replace"), length, crc, sectors, Info.unpack(r[40:72])))
    return out


def _pieces(client, address, key, length):
    data = bytearray()
    while len(data) < length:
        where = struct.pack("<I", len(data))
        told, piece = _ask(client, address, READ, key + where, size=4)
        if told != where or len(piece) != min(PIECE, length - len(data)):
            raise PedalError(1)
        data += piece
        yield len(data), length
    return bytes(data)


def read(client, entry: Entry):
    """-> the entry's data; the caller checks entry.crc."""
    return (yield from _pieces(client, READ_DATA, struct.pack("<I", entry.id), entry.length))


def get_current(client):
    """The loop that is in the looper, also while it plays -> (packed, info, crc). REJECTED: none, or it changed on the way."""
    r, _ = _ask(client, GET, READ, size=36)
    length, info = struct.unpack_from("<I", r)[0], Info.unpack(r[4:])
    data = yield from _pieces(client, GET_DATA, b"", length)
    r, _ = _ask(client, GET_END, READ, size=4)
    return data, info, struct.unpack("<I", r)[0]


def send(client, name: str, packed: bytes, info: Info):
    """-> id of the new loop."""
    _ask(client, BEGIN, WRITE, struct.pack("<BI", TYPE_LOOP, len(packed)) + name.encode("ascii", "replace")[:23].ljust(24, b"\0") + info.pack())
    done = False
    try:
        for at in range(0, len(packed), PIECE):
            _ask(client, DATA, WRITE, struct.pack("<I", at), packed[at:at + PIECE])
            yield min(at + PIECE, len(packed)), len(packed)
        r, _ = _ask(client, COMMIT, WRITE, struct.pack("<I", zlib.crc32(packed)), size=4)
        done = True
        return struct.unpack("<I", r)[0]
    finally:
        if not done:
            try:
                cancel(client)
            except (PedalError, TimeoutError, OSError, RuntimeError):
                pass                          # the pedal forgets it by itself after five seconds


def delete(client, id_: int):
    _ask(client, DELETE, WRITE, struct.pack("<I", id_))


def cancel(client):
    _ask(client, CANCEL, WRITE)


def save_on_pedal(client):
    """The loop in the looper goes into the storage; status() tells how far it is."""
    _ask(client, SAVE, WRITE)


def load_into_looper(client, id_: int):
    _ask(client, LOAD, WRITE, struct.pack("<I", id_))
