"""What the Editor knows about a patch: the effect/parameter table (made from the firmware by
firmware/opengp100/sources/tools/dump_effect_catalog.c) and a reader for the pedal's 782-byte preset record."""
from __future__ import annotations

import json
import struct
from dataclasses import dataclass, field
from functools import lru_cache
from pathlib import Path

RECORD_BYTES = 0x30E
NATIVE_MAGIC_AT = 0x308
BLOCK_START, BLOCK_SIZE, MAX_BLOCKS = 0x20, 68, 8
PARAMS_PER_BLOCK = 15


@dataclass(frozen=True)
class Param:
    index: int           # what SET_PARAM takes
    slot: int            # where the value sits in the record
    name: str
    min: float
    max: float
    default: float

    @property
    def step(self) -> float:
        whole = float(self.min).is_integer() and float(self.max).is_integer()
        return 1.0 if whole or (self.max - self.min) >= 20 else 0.1

    @property
    def decimals(self) -> int:
        return 0 if self.step >= 1 else 1


@dataclass(frozen=True)
class Effect:
    family: int
    index: int           # algorithm index inside its family (what REPLACE_BLOCK takes)
    id: int
    name: str
    params: tuple


class Catalog:
    def __init__(self, data: dict):
        self.families = [f["name"] for f in data["families"]]
        self._by_index, self._by_id = {}, {}
        for f in data["families"]:
            for a in f["algorithms"]:
                if not a["available"] or a["user_slot"]:
                    continue
                params = tuple(Param(p["index"], p["slot"], p["name"] or f"Param {p['index']}", p["min"], p["max"], p["default"])
                               for p in a["params"])
                e = Effect(f["id"], a["index"], a["id"], a["name"], params)
                self._by_index[(f["id"], a["index"])] = e
                self._by_id[(f["id"], a["id"])] = e

    def by_id(self, family: int, algorithm_id: int) -> Effect | None:
        return self._by_id.get((family, algorithm_id))

    def effects(self, family: int) -> list:
        return sorted((e for (f, _), e in self._by_index.items() if f == family), key=lambda e: e.index)


@lru_cache(maxsize=1)
def catalog() -> Catalog:
    path = Path(__file__).resolve().parent.parent / "data" / "opengp100_params.json"
    return Catalog(json.loads(path.read_text()))


@dataclass
class Block:
    id: int
    family: int
    algorithm_id: int
    enabled: bool
    values: list                       # 15 floats, by storage slot
    effect: Effect | None = None       # None = an effect this app does not know

    def value(self, param: Param) -> float:
        return self.values[param.slot]


EXP_START = BLOCK_START + MAX_BLOCKS * BLOCK_SIZE
EXP_TAG = 0xA1


@dataclass
class Expression:
    block_id: int
    parameter: int        # parameter index (what SET_PARAM takes)
    heel: float
    toe: float


@dataclass
class Patch:
    name: str
    tempo: int
    level: int
    blocks: list = field(default_factory=list)      # in signal order
    expression: Expression | None = None


class NotNative(ValueError):
    pass


def parse_record(record: bytes, cat: Catalog | None = None) -> Patch:
    cat = cat or catalog()
    if len(record) != RECORD_BYTES:
        raise ValueError("a preset record is 782 bytes")
    if record[NATIVE_MAGIC_AT:NATIVE_MAGIC_AT + 2] != b"OG":
        raise NotNative("This preset is not an OpenGP100 patch.")
    count = record[15]
    if record[14] != 1 or count > MAX_BLOCKS:
        raise ValueError("unsupported chain")
    patch = Patch(record[2:14].split(b"\0")[0].decode("ascii", "replace"), *struct.unpack_from("<HH", record, 0x272))
    for block_id in record[16:16 + count]:
        o = BLOCK_START + BLOCK_SIZE * block_id
        family, flags = record[o] - 1, record[o + 1]
        algorithm_id = struct.unpack_from("<I", record, o + 4)[0]
        values = list(struct.unpack_from("<15f", record, o + 8))
        patch.blocks.append(Block(block_id, family, algorithm_id, bool(flags & 1), values, cat.by_id(family, algorithm_id)))
    if record[EXP_START] == EXP_TAG:
        heel, toe = struct.unpack_from("<ff", record, EXP_START + 4)
        patch.expression = Expression(record[EXP_START + 1], record[EXP_START + 2], heel, toe)
    return patch
