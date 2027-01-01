"""Scenes (issue #60): presets that belong together, one below the other. The pedal keeps a mark for each preset that is a scene of the one above
it (storage/preset_order.c has the same rules). Here the marks are a set of positions."""
from .model import moved_position

MOST = 3                                       # presets of a song, the first one with them
MARK_BYTES = 25


def from_bytes(raw: bytes) -> set:
    return {i for i in range(len(raw) * 8) if raw[i // 8] >> i % 8 & 1}


def to_bytes(marks) -> bytes:
    raw = bytearray(MARK_BYTES)
    for i in marks:
        raw[i // 8] |= 1 << i % 8
    return bytes(raw)


def song(marks, position: int) -> list:
    """The positions of the song that this preset belongs to; [position] = it has no scenes."""
    first = position
    while first > 0 and first in marks:
        first -= 1
    first = position - (position - first) % MOST
    end = first + 1
    while end - first < MOST and end in marks:
        end += 1
    return list(range(first, end))


def counted(marks, count: int) -> set:
    """Without the marks that can not count: on the first preset, or on a fourth in a row."""
    return {i for i in marks if i < count and song(marks, i)[0] != i}


def moved(marks, moves) -> set:
    """The marks after single moves (from, to): each goes with its preset."""
    for source, target in moves:
        marks = {moved_position(i, source, target) for i in marks}
    return set(marks)


def without(marks, position: int) -> set:
    """The marks when this preset is emptied: the first one hands its song to the next, the others behind it stand alone."""
    group = song(marks, position)
    gone = {position, position + 1} if position == group[0] else set(range(position, group[-1] + 1))
    return set(marks) - (gone & set(group))


def plan(count: int, marks, rows, start: int) -> tuple:
    """The presets at `rows` go to `start` (counted without them). A song takes its scenes along, a scene that leaves its song is a preset of its
    own, and nothing lands inside another song. -> (rows, start, the marks afterwards)"""
    rows = sorted(set(rows))
    if len(rows) == 1:
        group, row = song(marks, rows[0]), rows[0]
        if row != group[0] and group[0] <= start <= group[-1]:
            return rows, start, set(marks)                         # inside its song: the places stay what they are
    down = start > rows[0]
    rest = [i for i in range(count) if i not in rows]
    follower = rest[start] if start < len(rest) else count         # what stands behind them then
    take = {i for row in rows for i in (song(marks, row) if song(marks, row)[0] == row else [row])}
    kept = {i for row in rows if song(marks, row)[0] == row for i in song(marks, row)[1:]}
    while follower in take:
        follower += 1
    if follower < count and song(marks, follower)[0] != follower and song(marks, follower)[0] not in take:
        group = song(marks, follower)
        follower = group[-1] + 1 if down else group[0]
    while follower in take:
        follower += 1
    rest = [i for i in range(count) if i not in take]
    start = sum(i < follower for i in rest)
    order = rest[:start] + sorted(take) + rest[start:]
    after = {place for place, i in enumerate(order) if i in marks and (i not in take or i in kept)}
    return sorted(take), start, after
