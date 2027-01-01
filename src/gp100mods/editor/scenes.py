"""Scenes (issue #60): up to three presets that the footswitches go through. They can be anywhere in the list: the pedal keeps a link from one to
the next (storage/preset_order.c), so nothing else moves for a scene. Here a song is a tuple of positions, the one of its own preset first."""
from .model import moved_position

MOST = 3                                       # presets of a song, the first one with them
PAGE = 40                                      # songs in one reply
NONE = 0xFF


def from_bytes(raw: bytes) -> list:
    return [tuple(p for p in raw[i:i + MOST] if p != NONE) for i in range(0, len(raw), MOST)]


def to_bytes(song) -> bytes:
    return bytes(song).ljust(MOST, bytes([NONE]))


def song(songs, position: int) -> list:
    """The positions of the song that this preset belongs to; [position] = it has no scenes."""
    return list(next((s for s in songs if position in s), (position,)))


def joined(songs, together) -> list:
    """These presets become one song, in this order. Each leaves the one it was in; the others there stay together."""
    rest = (tuple(p for p in s if p not in together) for s in songs)
    return sorted(s for s in (*rest, tuple(together)) if len(s) > 1)


def moved(songs, moves) -> list:
    """The songs after single moves (from, to)."""
    for source, target in moves:
        songs = [tuple(moved_position(p, source, target) for p in s) for s in songs]
    return sorted(songs)


def swap(a: int, b: int) -> list:
    """The moves that let two presets change places; all others stay where they are."""
    a, b = sorted((a, b))
    return [(b, a)] + ([(a + 1, b)] if b > a + 1 else [])
