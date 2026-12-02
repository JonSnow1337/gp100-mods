"""The Editor's connection to the pedal. Lives in its own thread so the window never waits for USB.

Every slot runs in that thread; results come back as signals. `connector()` -> (Client, close) so tests can use a fake pedal."""
from __future__ import annotations

import errno
import os
import time

from PySide6.QtCore import QObject, Signal, Slot

from gp100mods.editor import protocol


class NotReady(ConnectionError):
    """The pedal is not there yet (unplugged, starting up, port busy): the Editor keeps trying quietly."""


class Unavailable(ConnectionError):
    """Trying again will not help (other firmware, no permission): the Editor stops and tells the user."""


def real_connector():
    """Find the pedal by its USB product string (never by the MIDI port name), open its MIDI port. Runs in the worker thread."""
    from gp100mods import pedal
    u = pedal.updater()
    devices = u.discover()
    if not devices:
        if pedal.portable.pedals_without_midi():
            raise NotReady("A GP-100 is plugged in, but its MIDI port is not available yet (or another program, such as the "
                           "GP-100 app, is using it). Close other MIDI software.")
        raise NotReady("No pedal found. Connect the powered GP-100 by USB.")
    if len(devices) > 1:
        raise Unavailable("More than one GP-100 is connected. Leave only one plugged in.")
    d = devices[0]
    if d.is_recovery:
        raise Unavailable("The pedal is in recovery mode. Restart it, or install firmware on the Update pedal tab.")
    if d.is_stock or not d.is_opengp100:
        raise Unavailable("The pedal runs Valeton's firmware. Live editing needs OpenGP100 (Update pedal tab).")
    midi = u.Midi(d)
    try:
        midi.__enter__()
    except OSError as e:
        if e.errno == errno.EACCES:
            raise Unavailable(str(e)) from e
        raise NotReady(str(e)) from e
    return protocol.Client(protocol.MidiTransport(u, midi, timeout=0.7)), lambda: midi.__exit__(None, None, None)


class EditorWorker(QObject):
    connected = Signal(object)            # hello dict
    disconnected = Signal(str)            # why ("" = on request)
    searching = Signal(str)               # not connected yet, still trying (text for the user)
    unavailable = Signal(str)             # not connected, trying again will not help
    patchLoaded = Signal(bytes, object)   # record, status dict
    namesLoaded = Signal(object)          # list of 99 names
    applied = Signal(int, int, float)     # block id, parameter index, value the pedal applied
    saved = Signal()
    savedAs = Signal(int, str)
    failed = Signal(str)

    def __init__(self, connector=real_connector):
        super().__init__()
        self.connector, self.client, self._close = connector, None, None

    # -- helpers
    def _lost(self, error):
        self._drop()
        self.disconnected.emit(f"Lost the connection to the pedal ({error or 'no answer'}). Reconnect it and press Connect.")

    def _drop(self):
        if self._close:
            try:
                self._close()
            except Exception:                                  # noqa: BLE001
                pass
        self.client = self._close = None

    def _run(self, fn):
        """Run one pedal call; report a pedal refusal or a lost connection. Returns True if it worked."""
        if self.client is None:
            return False
        try:
            fn()
            return True
        except protocol.PedalError as e:
            self.failed.emit(f"The pedal said: {e}.")
        except (TimeoutError, OSError, RuntimeError) as e:
            self._lost(e)
        return False

    def _send_patch(self):
        def go():
            self.patchLoaded.emit(self.client.read_patch(), self.client.status())
        return self._run(go)

    # -- slots
    @Slot()
    def connect_pedal(self):
        """One attempt. Not there yet -> `searching` (the window tries again); a real problem -> `unavailable`."""
        if self.client is not None:
            return
        t0 = time.monotonic()
        try:
            self.client, self._close = self.connector()
        except NotReady as e:
            self.searching.emit(str(e)); return
        except Unavailable as e:
            self.unavailable.emit(str(e)); return
        except ConnectionError as e:
            self.unavailable.emit(str(e)); return
        except Exception as e:                                 # noqa: BLE001
            self.searching.emit(f"Could not open the pedal's MIDI port yet: {e}"); return
        hello = None
        for _ in range(3):                                     # a pedal that just started may miss the first questions
            try:
                hello = self.client.hello()
                break
            except (TimeoutError, OSError):
                continue
            except protocol.PedalError as e:
                self._drop(); self.unavailable.emit(f"The pedal said: {e}."); return
        if hello is None:
            self._drop()
            self.searching.emit("The pedal does not answer yet. If this stays, it needs OpenGP100 0.3.4 or newer "
                                "(Update pedal tab).")
            return
        if hello["protocol"] > protocol.PROTOCOL_VERSION:
            self._drop(); self.unavailable.emit("This pedal's editing protocol is newer than this app. Update the app."); return
        if os.environ.get("GP100_EDITOR_DEBUG"):
            print(f"[editor] connected in {time.monotonic() - t0:.2f} s, protocol {hello['protocol']}", flush=True)
        self.connected.emit(hello)
        self.refresh()

    @Slot()
    def disconnect_pedal(self):
        was = self.client is not None
        self._drop()
        if was:
            self.disconnected.emit("")

    @Slot()
    def refresh(self):
        if self._send_patch():
            self._run(lambda: self.namesLoaded.emit(self.client.names(0, 99)))

    @Slot(object)
    def set_params(self, changes):
        """changes: list of (block id, parameter index, value), already merged by the window."""
        for block, index, value in changes:
            if not self._run(lambda: self.applied.emit(block, index, self.client.set_param(block, index, value))):
                return

    @Slot(int, bool)
    def set_enabled(self, block, on):
        if self._run(lambda: self.client.set_enabled(block, on)):
            self._send_patch()

    @Slot(int, int)
    def set_footswitch(self, block, value):
        if self._run(lambda: self.client.set_footswitch(block, value)):
            self._send_patch()

    @Slot(int, int, int)
    def replace_block(self, position, family, algorithm):
        if self._run(lambda: self.client.replace_block(position, family, algorithm)):
            self._send_patch()

    @Slot()
    def save(self):
        if self._run(self.client.save):
            time.sleep(0.4)                    # the pedal writes its flash after answering
            self._send_patch()
            self.saved.emit()

    @Slot(int, str)
    def save_as(self, slot, name):
        """A copy goes to another slot; the working copy stays as it is (still unsaved)."""
        if self._run(lambda: self.client.save_as(slot, name)):
            time.sleep(0.4)                    # the pedal writes its flash after answering
            self._run(lambda: self.namesLoaded.emit(self.client.names(0, 99)))
            self.savedAs.emit(slot, name)

    @Slot(int)
    def recall(self, position):
        if self._run(lambda: self.client.recall(position)):
            self._send_patch()

    @Slot(int, int, int)
    def insert_block(self, position, family, algorithm):
        if self._run(lambda: self.client.insert_block(position, family, algorithm)):
            self._send_patch()

    @Slot(int)
    def remove_block(self, position):
        if self._run(lambda: self.client.remove_block(position)):
            self._send_patch()

    @Slot(int, int)
    def move_block(self, source, target):
        if self._run(lambda: self.client.move_block(source, target)):
            self._send_patch()

    @Slot()
    def new_patch(self):
        if self._run(self.client.new_patch):
            self._send_patch()

    @Slot(object, bool)
    def set_expression(self, link, reread):
        """link: (block id, parameter index, heel, toe) or None to clear. reread=False while a knob is being dragged."""
        if self._run(lambda: self.client.clear_expression() if link is None else self.client.set_expression(*link)) and reread:
            self._send_patch()

    @Slot(str, int, int)
    def set_fields(self, name, level, tempo):
        if self._run(lambda: self.client.set_fields(name, level, tempo)):
            self._send_patch()
