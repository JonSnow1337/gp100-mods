"""A fake OpenGP100 that follows the OG edit protocol on a real-layout preset record (same rules as vendor_sysex_og_edit.c)."""
import struct

from gp100mods.editor import model
from gp100mods.editor import protocol as P


def make_record(name, blocks, cat=None):
    """blocks: list of (family, algorithm id, enabled, {slot: value}) in signal order; block ids are 0, 1, 2 ..."""
    r = bytearray(model.RECORD_BYTES)
    r[2:2 + len(name)] = name.encode()
    r[14], r[15] = 1, len(blocks)
    for i, (family, algorithm_id, enabled, values) in enumerate(blocks):
        r[16 + i] = i
        o = model.BLOCK_START + model.BLOCK_SIZE * i
        r[o], r[o + 1] = family + 1, int(enabled)
        struct.pack_into("<I", r, o + 4, algorithm_id)
        for slot, v in values.items():
            struct.pack_into("<f", r, o + 8 + 4 * slot, v)
    struct.pack_into("<HH", r, 0x272, 120, 50)
    r[0x308:0x30A] = b"OG"
    return bytes(r)


class FakeOg:
    def __init__(self, presets=None):
        self.cat = model.catalog()
        muff = next(e for e in self.cat.effects(1) if e.name == "Muff")
        amp = self.cat.effects(2)[0]
        self.stored = presets or [make_record("WAH", [(1, muff.id, True, {0: 99, 1: 50, 2: 45}),
                                                      (2, amp.id, True, {0: 50, 1: 50, 2: 50})])] + [bytes(model.RECORD_BYTES)] * 98
        self.record = bytearray(self.stored[0])
        self.position, self.modified, self.calls, self.protocol, self.cpu_limit = 0, False, [], 5, None

    def _block(self, block_id):
        o = model.BLOCK_START + model.BLOCK_SIZE * block_id
        if block_id >= self.record[15] or self.record[o] == 0:
            return None
        return o, self.record[o] - 1, struct.unpack_from("<I", self.record, o + 4)[0]

    def exchange(self, address, cls, raw):
        self.calls.append((address, cls, bytes(raw)))
        if address == P.HELLO:
            return bytes([0, self.protocol, 8, 96, 9]) + struct.pack("<H", model.RECORD_BYTES)
        if address == P.STATUS:
            return bytes([0]) + struct.pack("<H", self.position) + bytes([int(self.modified), self.record[15]])
        if address == P.READ_PATCH:
            c = raw[0]
            return bytes([0, c]) + bytes(self.record[c * 96:(c + 1) * 96]) if c < 9 else bytes([1])
        if address == P.READ_NAMES:
            s, n = raw
            names = [bytes(self.stored[s + i][2:14]).split(b"\0")[0] for i in range(n)]
            return bytes([0, s, n]) + b"".join(x.ljust(12, b"\0") for x in names)
        if address == P.SET_PARAM:
            block = self._block(raw[0])
            if block is None:
                return bytes([3])
            o, family, algorithm_id = block
            effect = self.cat.by_id(family, algorithm_id)
            param = next((p for p in effect.params if p.index == raw[1]), None)
            if param is None:
                return bytes([4])
            values = list(struct.unpack_from("<15f", self.record, o + 8))
            current = model.Block(raw[0], family, algorithm_id, True, values, effect)
            rule = current.view(param)
            v = max(rule.min, min(rule.max, struct.unpack("<f", raw[2:])[0]))
            changed = values[param.slot] != v
            values[param.slot] = v
            struct.pack_into("<f", self.record, o + 8 + 4 * param.slot, v)
            if changed:                                      # a Sync switch restarts what it re-purposes
                for p in current.synced_by(param):
                    struct.pack_into("<f", self.record, o + 8 + 4 * p.slot, current.view(p).default)
            self.modified = True
            return bytes([0]) + struct.pack("<f", v)
        if address == P.SET_ENABLED:
            block = self._block(raw[0])
            if block is None:
                return bytes([3])
            self.record[block[0] + 1] = (self.record[block[0] + 1] & ~1) | raw[1]
            self.modified = True
            return bytes([0])
        if address == P.REPLACE_BLOCK:
            position, family, algorithm = raw[0], raw[1], struct.unpack("<H", raw[2:])[0]
            effect = self.cat._by_index.get((family, algorithm))
            if position >= self.record[15] or effect is None:
                return bytes([8])
            o = model.BLOCK_START + model.BLOCK_SIZE * self.record[16 + position]
            struct.pack_into("<I", self.record, o + 4, effect.id)
            for p in effect.params:
                struct.pack_into("<f", self.record, o + 8 + 4 * p.slot, p.default)
            self.modified = True
            return bytes([0])
        if address == P.NEW_PATCH:
            self.record[14:0x240] = bytes(0x240 - 14)
            self.record[14] = 1
            self.record[0x308:0x30A] = b"OG"
            self.modified = True
            return bytes([0])
        if not self.record[0x308:0x30A] == b"OG" and address not in (P.SAVE, P.SAVE_AS, P.RECALL):
            return bytes([2])
        if address == P.SET_FOOTSWITCH:
            if len(raw) != 2 or raw[1] > model.FS_TOE:
                return bytes([1])
            block = self._block(raw[0])
            if block is None:
                return bytes([3])
            e = model.EXP_START
            linked = self.record[e] == model.EXP_TAG and self.record[e + 1] == raw[0]
            if raw[1] == model.FS_TOE and not linked:
                return bytes([4])
            o = block[0]
            self.record[o + 1] = (self.record[o + 1] & 1) | ((raw[1] & 3) << 1)
            if linked:
                self.record[e + model.EXP_TOE_SWITCH] = int(raw[1] == model.FS_TOE)
            self.modified = True
            return bytes([0])
        if address == P.INSERT_BLOCK:
            position, family, algorithm = raw[0], raw[1], struct.unpack("<H", raw[2:])[0]
            effect = self.cat._by_index.get((family, algorithm))
            count = self.record[15]
            if effect is None or position > count:
                return bytes([1])
            if count >= 8:
                return bytes([7])
            if self.cpu_limit is not None and count >= self.cpu_limit:
                return bytes([5])
            used = set(self.record[16:16 + count])
            block_id = next(i for i in range(8) if i not in used)
            self.record[16 + position + 1:16 + count + 1] = self.record[16 + position:16 + count]
            self.record[16 + position] = block_id
            self.record[15] = count + 1
            o = model.BLOCK_START + model.BLOCK_SIZE * block_id
            self.record[o:o + model.BLOCK_SIZE] = bytes(model.BLOCK_SIZE)
            self.record[o], self.record[o + 1] = family + 1, 1
            struct.pack_into("<I", self.record, o + 4, effect.id)
            for p in effect.params:
                struct.pack_into("<f", self.record, o + 8 + 4 * p.slot, p.default)
            self.modified = True
            return bytes([0])
        if address == P.REMOVE_BLOCK:
            count = self.record[15]
            if raw[0] >= count:
                return bytes([3])
            block_id = self.record[16 + raw[0]]
            self.record[16 + raw[0]:16 + count - 1] = self.record[17 + raw[0]:16 + count]
            self.record[16 + count - 1] = 0
            self.record[15] = count - 1
            o = model.BLOCK_START + model.BLOCK_SIZE * block_id
            self.record[o:o + model.BLOCK_SIZE] = bytes(model.BLOCK_SIZE)
            if self.record[model.EXP_START] == model.EXP_TAG and self.record[model.EXP_START + 1] == block_id:
                self.record[model.EXP_START:model.EXP_START + 12] = bytes(12)
            self.modified = True
            return bytes([0])
        if address == P.MOVE_BLOCK:
            count = self.record[15]
            if raw[0] >= count or raw[1] >= count:
                return bytes([3])
            order = list(self.record[16:16 + count])
            order.insert(raw[1], order.pop(raw[0]))
            self.record[16:16 + count] = bytes(order)
            self.modified = True
            return bytes([0])
        if address == P.SET_EXPRESSION:
            e = model.EXP_START
            if raw == b"\xff":
                self.record[e:e + 12] = bytes(12)
            else:
                block = self._block(raw[0])
                if block is None:
                    return bytes([3])
                effect = self.cat.by_id(block[1], block[2])
                param = next((p for p in effect.params if p.index == raw[1]), None)
                if param is None:
                    return bytes([4])
                heel, toe = struct.unpack("<ff", raw[2:10])
                values = list(struct.unpack_from("<15f", self.record, block[0] + 8))
                rule = model.Block(raw[0], block[1], block[2], True, values, effect).view(param)
                keep = int(self.record[e] == model.EXP_TAG and self.record[e + 1] == raw[0]    # the same effect keeps its
                           and self.record[e + model.EXP_TOE_SWITCH] == 1)                     # toe switch, a new one does not
                self.record[e:e + 12] = bytes([model.EXP_TAG, raw[0], raw[1], keep]) + struct.pack(
                    "<ff", max(rule.min, min(rule.max, heel)), max(rule.min, min(rule.max, toe)))
            self.modified = True
            return bytes([0])
        if address == P.SET_FIELDS:
            name = bytes(raw[:12])
            level, tempo = struct.unpack("<HH", raw[12:16])
            if not name.endswith(b"\0") or level > 100 or not 40 <= tempo <= 250:
                return bytes([1])
            self.record[2:14] = name
            struct.pack_into("<HH", self.record, 0x272, tempo, level)
            self.modified = True
            return bytes([0])
        if address == P.SAVE:
            self.stored[self.position] = bytes(self.record)
            self.modified = False
            return bytes([0])
        if address == P.SAVE_AS:
            name = bytes(raw[1:13])
            if (len(raw) != 13 or raw[0] >= len(self.stored) or raw[0] == self.position or name[0] == 0
                    or not name.endswith(b"\0")):
                return bytes([1])
            copy = bytearray(self.record)
            copy[2:14] = name
            self.stored[raw[0]] = bytes(copy)         # the working copy and its unsaved mark are left alone
            return bytes([0])
        if address == P.RECALL:
            self.position, self.record, self.modified = raw[0], bytearray(self.stored[raw[0]]), False
            return bytes([0])
        raise AssertionError(hex(address))

    def connector(self):
        return P.Client(self), lambda: None
