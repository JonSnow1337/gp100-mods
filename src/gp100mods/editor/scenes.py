"""Scenes (issue #60): shortcuts from a preset to one or two others, which the footswitches go through with it. They stay normal presets, and one
can be a scene of several. The pedal keeps them with the order (storage/preset_order.c, the same rules). Here a song is a tuple of positions: the
preset with the shortcuts, then its scenes."""
from .model import moved_position

MOST = 3                                       # presets of a song, the first one with them
NONE = 0xFF


def from_bytes(raw: bytes) -> list:
    return [tuple(p for p in raw[i:i + MOST] if p != NONE) for i in range(0, len(raw), MOST)]


def to_bytes(song) -> bytes:
    return bytes(song).ljust(MOST, bytes([NONE]))


def song(songs, position: int, home=None) -> list:
    """The song around this preset: that of `home` if the preset is in it, else its own, else the first one it is a scene of. [position] = none."""
    found = [s for s in songs if position in s]
    return list(next((s for s in found if s[0] == home), None) or next((s for s in found if s[0] == position), None) or (found or [(position,)])[0])


def written(songs, new) -> list:
    """The first preset of `new` has the others as its scenes, or none."""
    return sorted([s for s in songs if s[0] != new[0]] + ([tuple(new)] if len(new) > 1 else []))


def without(songs, position: int) -> list:
    """What to write when this preset is deleted."""
    return [s[:1] if s[0] == position else tuple(p for p in s if p != position) for s in songs if position in s]


def moved(songs, moves) -> list:
    """The songs after single moves (from, to)."""
    for source, target in moves:
        songs = [tuple(moved_position(p, source, target) for p in s) for s in songs]
    return sorted(songs)
