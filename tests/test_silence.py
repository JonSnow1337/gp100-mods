"""When a sound ends or is stopped, its stream closes: a player without pieces sends silence for ever, and USB audio costs the pedal power for effects."""
import threading
import time

import numpy as np
import pytest

pytest.importorskip("PySide6")
from gp100mods.app import beat_bar, listening, output_problem, riff_card  # noqa: E402
from gp100mods.app.session import Plan, Session  # noqa: E402
from gp100mods.music import audio  # noqa: E402
from test_beat import listen_at, m  # noqa: E402,F401
from test_riff import world  # noqa: E402,F401
from test_studio import card, studio, wait  # noqa: E402,F401


class Count:
    """Gives a studio players without sound, and knows which ones were started and never stopped or ended."""

    def __init__(self, studio):                                                                     # noqa: F811
        self.started, count = [], self

        class Player:
            over, gain = False, 1.0

            def __init__(self, failed=None, to=None):
                pass

            def start(self):
                count.started.append(self)

            def add(self, _sound, starts=None, done=None):
                if starts:
                    starts(time.perf_counter())

            def stop(self):
                self.over = True
            finish = stop
        studio.player_class = Player

    def left(self):
        return [p for p in self.started if not p.over]


# ---- the player itself
@pytest.mark.parametrize("way", ["stopped", "stopped at once", "ended", "ended without a sound", "broken"])
def test_a_player_closes_its_stream(monkeypatch, way):
    closed, opened = threading.Event(), []

    class Pcm:
        def __init__(self, *_):
            opened.append(self)

        def begin(self, _silence):
            pass

        def delay(self):
            return 0

        def write(self, block):
            time.sleep(.0005)
            if way == "broken" and block.any():
                raise OSError(19, "unplugged")
            return True

        def close(self):
            closed.set()
    monkeypatch.setattr(audio, "Pcm", Pcm)
    monkeypatch.setattr(audio, "POSSIBLE", True)
    said = []
    player = audio.Player(said.append)
    if way == "stopped at once":
        player.stop()
    player.start()
    if way not in ("stopped at once", "ended without a sound"):
        player.add(np.full(3000, .5, np.float32))
    if way == "stopped":
        player.stop()
    if way.startswith("ended"):
        player.finish()
    player.thread.join(3)
    assert not player.thread.is_alive() and (closed.is_set() or not opened) and bool(said) == (way == "broken")


# ---- the beat bar
def test_the_beat_starts_once_when_the_output_comes_back(world, m, monkeypatch):                    # noqa: F811
    listen_at(m, beat_bar.PEDALS_JACKS)
    count, state = Count(m.studio), [(audio.MUTED, "")]
    monkeypatch.setattr(output_problem.audio, "output_problem", lambda: state[0])
    m.toggle()
    assert m.on and not count.started                        # refused: the output is muted
    m.toggle()
    state[0] = ("", "")
    m.toggle()
    assert len(count.started) == 1 and count.left() == [m.player]
    m.toggle()
    assert not count.left()

    state[0] = (audio.MUTED, "")                             # the same, and the output comes back by itself
    m.toggle()
    state[0] = ("", "")
    m.problem.check()
    assert count.left() == [m.player]
    m.toggle()
    assert not count.left()


def test_nothing_of_the_beat_is_left(world, m):                                                     # noqa: F811
    listen_at(m, beat_bar.PEDALS_JACKS)
    count = Count(m.studio)
    for end in (m.stop, m.leave, m.pause, lambda: m._failed(m.player, "unplugged"), lambda: (m.toggle(), m.toggle(), m.toggle())):
        m.stop()
        m.toggle()
        assert count.left() == [m.player] and m.player
        end()
        assert not count.left() and m.player is None
        m.stop()
    m.toggle()
    for where in (listening.HERE, beat_bar.PEDALS_JACKS):   # another output while it plays
        listen_at(m, where)
        assert count.left() == [m.player] and m.player
    m.stop()
    assert not count.left()


# ---- the riff through the effects
@pytest.mark.parametrize("state", [riff_card.STARTING, riff_card.PLAYING])
@pytest.mark.parametrize("end", ["stop", "twice", "leave", "unplugged", "beat"])
def test_nothing_of_the_riff_is_left(world, m, state, end):                                         # noqa: F811
    listen_at(m, beat_bar.PEDALS_JACKS)
    card_, count = world.riff, Count(world.studio)                                                  # noqa: F811
    card_.sound, card_.gain = np.full(2000, .2, np.float32), None if state == riff_card.STARTING else 1.0
    card_._show()
    m.toggle()
    card_.play_btn.click()
    assert card_.state == state and m.paused and len(count.left()) == 1                             # the metronome has made room
    m.stop()
    if end == "stop":
        card_.play_btn.click()
    elif end == "twice":
        for _ in range(3):
            card_.play_btn.click()
    elif end == "leave":
        card_.set_open(False)
    elif end == "unplugged":
        world._on_disconnected("gone")
    elif end == "beat":
        m.toggle()
        assert count.left() == [m.player]
        m.toggle()
    assert card_.state == riff_card.IDLE and not count.left() and not world.studio.listening
    world.wait(lambda: False, .3)                            # a late answer of the pedal starts nothing again
    assert not count.left() and not world.studio.listening


# ---- practising
def test_nothing_of_a_session_or_an_example_is_left(studio):                                        # noqa: F811
    count, session = Count(studio), Session(studio, marking=False)
    plan = Plan([], .3, np.zeros(4410, np.float32))
    session.start(plan)
    session.stop()                                           # before the first note
    session.start(plan)
    session.start(plan)                                      # twice quickly
    assert count.left() == [session.player]
    wait(lambda: not session.running)                        # the end of the song
    assert not count.left()
    studio.play(np.zeros(4410, np.float32))
    first = studio._player
    studio.play(np.zeros(4410, np.float32))
    assert first.over and not count.left()


def test_a_late_error_leaves_no_recorder_behind(studio, card):                                      # noqa: F811
    stopped = []

    class Recorder(card.Recorder):
        def stop(self):
            stopped.append(self)
            super().stop()
    studio.recorder_class = Recorder
    studio.listen("me", pitch=False)
    first = studio.recorder
    studio._failed.emit("unplugged")
    assert stopped == [first] and not studio.listening and studio.error
    studio.listen("me", pitch=False)
    second = studio.recorder
    studio._recorder_failed("unplugged")                     # said by the first one, heard only now
    assert stopped == [first, second] and not studio.listening
