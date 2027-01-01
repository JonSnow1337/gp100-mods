"""Loops of the pedal's Looper as WAV files. On the pedal they are packed (firmware looper/loop_codec.h); here they are ordinary 16-bit WAV files
with one chunk more ("OGlp": the pedal's own 32 bytes about the loop), so that one that comes back plays as it did.

`info` is what the firmware keeps beside a loop: codec, channels, position (0 = it plays after the effects, 1 = before), flags (1 = the end joins
the beginning without a fade), rate, frames, tempo of the drums (0 = none)."""
from __future__ import annotations

import struct
import zlib
from dataclasses import dataclass, replace
from pathlib import Path

import numpy as np

from gp100mods.i18n import tr

RATE = 44100
BLOCK_FRAMES, BLOCK_BYTES = 40, 21
CHUNK = b"OGlp"
CODEC_LMS4, SEAMLESS = 1, 1
AFTER, BEFORE = 0, 1                     # Info.position
INFO = struct.Struct("<4B2IH18x")
LONGEST = {AFTER: 4013100 // 2, BEFORE: 4013100}      # frames the Looper holds


class LoopError(Exception):
    """A file or a loop that cannot be used; the text is for the player."""


@dataclass(frozen=True)
class Info:
    channels: int
    position: int
    frames: int
    flags: int = 0
    tempo: int = 0
    rate: int = RATE
    codec: int = CODEC_LMS4

    def pack(self) -> bytes:
        return INFO.pack(self.codec, self.channels, self.position, self.flags, self.rate, self.frames, self.tempo)

    @classmethod
    def unpack(cls, raw: bytes) -> "Info":
        codec, channels, position, flags, rate, frames, tempo = INFO.unpack(raw[:INFO.size])
        return cls(channels, position, frames, flags, tempo, rate, codec)

    @property
    def usable(self) -> bool:
        return (self.codec == CODEC_LMS4 and self.position in (AFTER, BEFORE) and 1 <= self.channels <= 2 - self.position
                and self.rate == RATE and 0 < self.frames <= LONGEST[self.position])

    @property
    def packed_bytes(self) -> int:
        return -(-self.frames // BLOCK_FRAMES) * BLOCK_BYTES * self.channels


def _library():
    from gp100mods.fxbuilder import audition
    lib = audition.load_library()
    if lib is None or not hasattr(lib, "fxa_loop_encode"):
        raise LoopError(tr("A part of this app is missing or too old (the sound library). Build or install the app again."))
    return lib


def pack(samples: np.ndarray) -> bytes:
    """int16 samples, one column per channel."""
    frames, channels = samples.shape
    whole = np.zeros((-(-frames // BLOCK_FRAMES) * BLOCK_FRAMES, channels), np.int16)
    whole[:frames] = samples
    out = np.zeros(len(whole) // BLOCK_FRAMES * BLOCK_BYTES * channels, np.uint8)
    _library().fxa_loop_encode(whole.ctypes.data, frames, channels, out.ctypes.data)
    return out.tobytes()


def unpack(packed: bytes, info: Info) -> np.ndarray:
    if not info.usable or len(packed) != info.packed_bytes:
        raise LoopError(tr("This loop is damaged, or a newer firmware made it."))
    data = np.frombuffer(packed, np.uint8).copy()
    out = np.zeros((-(-info.frames // BLOCK_FRAMES) * BLOCK_FRAMES, info.channels), np.int16)
    _library().fxa_loop_decode(data.ctypes.data, info.frames, info.channels, out.ctypes.data)
    return out[:info.frames]


def wav_bytes(samples: np.ndarray, info: Info) -> bytes:
    channels = samples.shape[1]
    fmt = struct.pack("<HHIIHH", 1, channels, RATE, RATE * 2 * channels, 2 * channels, 16)
    data = samples.astype("<i2").tobytes()
    body = b"WAVE" + b"".join(tag + struct.pack("<I", len(part)) + part for tag, part in ((b"fmt ", fmt), (CHUNK, info.pack()), (b"data", data)))
    return b"RIFF" + struct.pack("<I", len(body)) + body


def _own_info(data: bytes) -> Info | None:
    at = 12
    while at + 8 <= len(data):
        tag, size = data[at:at + 4], struct.unpack_from("<I", data, at + 4)[0]
        if tag == CHUNK and size >= INFO.size and at + 8 + INFO.size <= len(data):
            return Info.unpack(data[at + 8:at + 8 + INFO.size])
        at += 8 + size + (size & 1)
    return None


def read_file(path) -> tuple[np.ndarray, Info]:
    """A loop from a WAV file, this app's or any other. Another one plays after the effects, as it sounds, and without a gap where it starts over."""
    from gp100mods.fxbuilder.audition import load_wav
    path = Path(path)
    try:
        sound, own = load_wav(path, channels=True), _own_info(path.read_bytes())
    except (OSError, ValueError) as e:
        raise LoopError(f"{path.name}: {e}") from e
    if sound.shape[1] > 2:
        raise LoopError(tr("{file}: only mono and stereo files can be sent.", file=path.name))
    samples = np.clip(np.rint(sound * 32768), -32768, 32767).astype(np.int16)
    if samples.shape[1] == 2 and (samples[:, 0] == samples[:, 1]).all():
        samples = samples[:, :1]                          # half the room, and the pedal plays it on both sides
    info = Info(samples.shape[1], AFTER, len(samples), SEAMLESS)
    if own is not None and replace(own, channels=info.channels, frames=info.frames, rate=RATE, codec=CODEC_LMS4).usable:
        info = replace(info, position=own.position, flags=own.flags, tempo=own.tempo)
    if info.frames > LONGEST[info.position]:
        raise LoopError(tr("{file} is {seconds} s long. The Looper holds {most} s.", file=path.name, seconds=round(info.frames / RATE),
                           most=LONGEST[info.position] // RATE))
    return samples, info


def pedal_name(path) -> str:
    """The pedal's screen has ASCII and room for 23 characters."""
    return "".join(c if " " <= c <= "~" else "_" for c in Path(path).stem)[:23].strip() or "Loop"


def file_name(name: str) -> str:
    return "".join("_" if c in '<>:"/\\|?*' or c < " " else c for c in name).strip(" .") or "Loop"


def store(folder, name: str, packed: bytes, info: Info, crc: int) -> Path:
    """Write a loop from the pedal as a WAV file and read it back. A file that is the same already stays; another one with this name is kept."""
    if zlib.crc32(packed) != crc:
        raise LoopError(tr("The loop did not arrive whole. Try again."))
    data = wav_bytes(unpack(packed, info), info)
    folder = Path(folder)
    try:
        folder.mkdir(parents=True, exist_ok=True)
        for number in range(1, 10000):
            path = folder / (file_name(name) + (f" ({number})" if number > 1 else "") + ".wav")
            if path.exists():
                if path.stat().st_size == len(data) and path.read_bytes() == data:
                    return path
                continue
            part = path.with_suffix(".part")
            part.write_bytes(data)
            if part.read_bytes() != data:
                raise OSError(tr("the file is not what was written"))
            part.replace(path)
            return path
    except OSError as e:
        raise LoopError(tr("Could not save the loop: {error}", error=e)) from e
    raise LoopError(tr("Could not save the loop: {error}", error=folder))
