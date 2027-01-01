"""Saved loops: WAV files (gp100mods.loops), the commands (editor.loop_store) and the Looper window."""
import os
import wave
import zlib

import numpy as np
import pytest

from fake_og import FakeOg
from gp100mods import loops as L
from gp100mods.editor import loop_store as S, model, protocol as P
from test_editor_gui import qapp, wait_for  # noqa: F401


def guitar(frames=44100, channels=2):
    t = np.arange(frames) / 44100
    return np.stack([(9000 * np.exp(-2 * t) * np.sin(6.2832 * f * t)).astype(np.int16) for f in (110, 82.4)[:channels]], axis=1)


def wav(path, samples, rate=44100):
    with wave.open(str(path), "wb") as w:
        w.setnchannels(samples.shape[1]); w.setsampwidth(2); w.setframerate(rate); w.writeframes(samples.astype("<i2").tobytes())
    return path


def finish(steps):
    while True:
        try:
            next(steps)
        except StopIteration as e:
            return e.value


def test_a_loop_survives_the_way_to_the_pedal_and_back(tmp_path):
    for channels, position in ((2, L.AFTER), (1, L.AFTER), (1, L.BEFORE)):
        samples = guitar(30001, channels)
        info = L.Info(channels, position, 30001, flags=position, tempo=97)
        packed = L.pack(samples)
        assert len(packed) == info.packed_bytes and L.Info.unpack(info.pack()) == info and len(info.pack()) == 32
        back = L.unpack(packed, info)
        assert back.shape == samples.shape and np.abs(back.astype(int) - samples).max() < 200
        file = L.store(tmp_path, f"a {channels} {position}", packed, info, zlib.crc32(packed))
        again, known = L.read_file(file)
        assert known == info and (again == back).all()                # its place, its tempo and its seam come back
        with wave.open(str(file)) as w:                                # an ordinary WAV file for everybody else
            assert (w.getnchannels(), w.getframerate(), w.getnframes()) == (channels, 44100, 30001)


def test_files_keep_their_neighbours(tmp_path):
    packed, info = L.pack(guitar(500)), L.Info(2, L.AFTER, 500)
    other = L.pack(guitar(500) // 2)
    first = L.store(tmp_path, 'Loop: "1"', packed, info, zlib.crc32(packed))
    assert L.store(tmp_path, 'Loop: "1"', packed, info, zlib.crc32(packed)) == first         # the same loop once
    second = L.store(tmp_path, 'Loop: "1"', other, info, zlib.crc32(other))
    assert second != first and len(list(tmp_path.iterdir())) == 2
    with pytest.raises(L.LoopError):
        L.store(tmp_path, "x", packed, info, 1)
    for bad in (L.Info(2, L.BEFORE, 500), L.Info(2, L.AFTER, 501 + 40), L.Info(2, L.AFTER, 500, codec=2), L.Info(3, L.AFTER, 500)):
        with pytest.raises(L.LoopError):
            L.store(tmp_path, "x", packed, bad, zlib.crc32(packed))
    assert len(list(tmp_path.iterdir())) == 2


def test_other_wav_files(tmp_path):
    both = np.repeat(guitar(4000, 1), 2, axis=1)
    samples, info = L.read_file(wav(tmp_path / "both.wav", both))
    assert info == L.Info(1, L.AFTER, 4000, L.SEAMLESS) and (samples == both[:, :1]).all()      # two equal sides need half the room
    samples, info = L.read_file(wav(tmp_path / "slow.wav", guitar(4800), 48000))
    assert info.channels == 2 and info.frames == 4410
    (tmp_path / "text.wav").write_text("no sound")
    for path in (tmp_path / "text.wav", tmp_path / "missing.wav", wav(tmp_path / "long.wav", np.zeros((46 * 44100, 1), np.int16))):
        with pytest.raises(L.LoopError):
            L.read_file(path)
    assert L.pedal_name("/x/Größe of a very long name.wav") == "Gr__e of a very long na" and L.pedal_name("/x/ .wav") == "Loop"


def test_no_update_file_reaches_the_loops():
    import re
    from pathlib import Path
    from gp100mods import update_file
    head = Path(__file__).parents[1] / "firmware/opengp100/sources/storage/user_store.h"
    base, end = (int(re.search(rf"GP100_USER_STORE_{name} UINT32_C\((\w+)\)", head.read_text())[1], 16) for name in ("BASE", "END"))
    slot, cabinets = 0x80000, 0x680000
    assert slot + update_file.SEC0_SIZE <= base < end <= cabinets


def pedal(protocol=P.LOOPS_PROTOCOL):
    f = FakeOg()
    f.protocol = protocol
    f.stored += [bytes(model.RECORD_BYTES)] * (198 - len(f.stored))
    return f


def test_the_commands():
    f = pedal()
    c = P.Client(f)
    for n in (0, 1, 6, 7, 8, 223, 224):
        data = os.urandom(n)
        assert S.unpack7(S.pack7(data)) == data and all(b < 128 for b in S.pack7(data))
    packed, info = L.pack(guitar(20000)), L.Info(2, L.AFTER, 20000)
    id_ = finish(S.send(c, "My loop", packed, info))
    f._keep("other", bytes(32), b"xyz", kind=9)                        # something a later firmware stores
    entry, other = S.entries(c)
    assert (entry.id, entry.name, entry.info, entry.length, other.type) == (id_, "My loop", info, len(packed), 9)
    assert finish(S.read(c, entry)) == packed and zlib.crc32(packed) == entry.crc
    f.loop_data = info.pack(), packed
    assert finish(S.get_current(c)) == (packed, info, zlib.crc32(packed))
    free = S.status(c)["free"]
    assert S.room(S.status(c), 1) == (free - 1) * 4096 // 21 * 40
    S.delete(c, id_)
    assert [e.type for e in S.entries(c)] == [9] and S.status(c)["free"] == free + 1 + entry.sectors
    f.store_sectors = 5
    with pytest.raises(P.PedalError) as e:
        finish(S.send(c, "big", packed, info))
    assert e.value.status == S.NO_ROOM
    f.store_sectors, steps = 900, S.send(c, "stopped", packed, info)
    next(steps)
    steps.close()                                                      # cancelled: the pedal is told
    assert f._store_next is None and len(f.store) == 1


@pytest.fixture
def window(qapp, tmp_path):                                                                        # noqa: F811
    from gp100mods.app import loops_box
    from gp100mods.app.editor_page import EditorPage
    loops_box.app_settings().setValue(loops_box.FOLDER, str(tmp_path / "loops"))
    f = pedal()
    page = EditorPage(connector=f.connector)
    page.show()
    assert wait_for(lambda: page.patch is not None and page.names, qapp)
    page._open_looper()
    d = page._looper_window
    assert wait_for(lambda: d.state is not None and d.loops.room.text(), qapp)
    yield f, d, d.loops, tmp_path / "loops"
    d.close()
    page.shutdown()
    page.close()
    loops_box.app_settings().remove(loops_box.FOLDER)


def test_get_all_and_make_room(window, qapp):                                                      # noqa: F811
    f, d, b, folder = window
    assert not b.get.isEnabled() and not b.get_current.isEnabled() and b.send.isEnabled()
    packed, info = L.pack(guitar(9000)), L.Info(2, L.AFTER, 9000, tempo=90)
    for i in range(3):
        f._keep(f"Loop {i + 1}", info.pack(), packed)                  # saved by hand on the pedal: the list finds them
    f._keep("other", bytes(32), b"xyz", kind=9)
    assert wait_for(lambda: len(b.entries) == 3, qapp)
    assert [e.name for e in b.entries] == ["Loop 3", "Loop 2", "Loop 1"] and "90" in b.list.item(0).text()
    asked = []
    b._sure = lambda *texts: (asked.append(texts), False)[1]
    b.get.click()
    assert wait_for(lambda: asked and not b.busy, qapp)
    assert sorted(p.name for p in folder.iterdir()) == ["Loop 1.wav", "Loop 2.wav", "Loop 3.wav"] and len(f.store) == 4      # No: all still there
    b._sure = lambda *texts: True
    b.get.click()
    assert wait_for(lambda: not b.entries and not b.busy, qapp)
    assert [e[1] for e in f.store] == [9] and len(list(folder.iterdir())) == 3


def test_a_damaged_loop_is_not_deleted(window, qapp):                                              # noqa: F811
    f, d, b, folder = window
    packed, info = L.pack(guitar(9000)), L.Info(2, L.AFTER, 9000)
    f._keep("good", info.pack(), packed)
    f._keep("bad", info.pack(), packed[:-42])
    assert wait_for(lambda: len(b.entries) == 2, qapp)
    b._sure = lambda *texts: True
    b.get.click()
    assert wait_for(lambda: len(f.store) == 1 and not b.busy, qapp)
    assert f.store[0][2] == "bad" and [p.name for p in folder.iterdir()] == ["good.wav"]


def test_the_loop_in_the_looper(window, qapp, monkeypatch):                                        # noqa: F811
    from PySide6.QtWidgets import QFileDialog
    f, d, b, folder = window
    info = L.Info(1, L.BEFORE, 9000)
    f.loop_data = info.pack(), L.pack(guitar(9000, 1))
    f.loop.update(state=P.LOOP_RECORD)
    assert wait_for(lambda: d.state["state"] == P.LOOP_RECORD, qapp) and not b.get_current.isEnabled()
    f.loop.update(state=P.LOOP_PLAY, length=9000)
    assert wait_for(lambda: b.get_current.isEnabled(), qapp)
    b.get_current.click()
    assert wait_for(lambda: not b.busy and d.note.text(), qapp)
    file, = folder.iterdir()
    assert L.read_file(file)[1] == info and file.name in d.note.text()
    b.keep_current.click()
    assert wait_for(lambda: len(b.entries) == 1 and not b.busy and d.state["stored"], qapp)
    assert not b.keep_current.isEnabled() and b.get_current.isEnabled()          # once is enough on the pedal
    monkeypatch.setattr(QFileDialog, "getOpenFileNames", staticmethod(lambda *a, **k: ([str(file)], "")))
    b.send.click()
    assert wait_for(lambda: len(b.entries) == 2 and not b.busy, qapp)
    assert f.store[0][3:] == (info.pack(), f.loop_data[1]) and f.store[1][3] == info.pack()
    f.loop_data = None
    b._sure = lambda *texts: True
    b.list.item(0).setSelected(True)
    b.load.click()
    assert wait_for(lambda: f.loop_data is not None and not b.busy and d.state["state"] == P.LOOP_STOPPED, qapp)
    f.store_sectors = 3
    b.send.click()
    assert wait_for(lambda: not b.busy and "room" in d.note.text(), qapp)


def test_a_bug_in_a_job_does_not_block_the_next_one(window, qapp, monkeypatch):                     # noqa: F811
    import watchers
    f, d, b, folder = window
    info = L.Info(1, L.BEFORE, 9000)
    f.loop_data = info.pack(), L.pack(guitar(9000, 1))
    f.loop.update(state=P.LOOP_PLAY, length=9000)
    assert wait_for(lambda: b.get_current.isEnabled(), qapp)
    with monkeypatch.context() as m:
        m.setattr(L, "store", lambda *a: 1 // 0)
        b.get_current.click()
        assert wait_for(lambda: not b.busy and d.note.text(), qapp)
        assert any("ZeroDivisionError" in x for x in watchers.found)
        watchers.found.clear()
    b.get_current.click()
    assert wait_for(lambda: folder.exists() and list(folder.glob("*.wav")) and not b.busy, qapp)


def test_older_firmware_has_no_list(qapp):                                                          # noqa: F811
    from gp100mods.app.editor_page import EditorPage
    f = pedal(16)
    page = EditorPage(connector=f.connector)
    page.show()
    assert wait_for(lambda: page.patch is not None and page.names, qapp)
    page._open_looper()
    assert page._looper_window.loops is None
    page._looper_window.close()
    page.shutdown()
    page.close()
