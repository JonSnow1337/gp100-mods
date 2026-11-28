"""Windows and macOS versions of the updater's Linux-only parts: finding the pedal, MIDI input/output, and safe file writes.

The updater decides what it may send from the pedal's USB product ID and product name (for example, the message that makes
Valeton's firmware enter recovery means "factory reset" to OpenGP100). So both are read from the operating system's USB
device list, exactly as the Linux version does, and never guessed from MIDI port names, which a vendor driver may change.
"""
from __future__ import annotations

import ctypes
import errno
import os
import plistlib
import queue
import re
import subprocess
import sys
import tempfile
import threading
import time
import uuid
from collections import deque
from dataclasses import dataclass
from pathlib import Path

VENDOR_ID = 0x84EF
PORT_PATTERN = re.compile(r"gp[- ]?100|valeton", re.I)
SECOND_PORT = re.compile(r"^MIDI(IN|OUT)\d", re.I)
SETTLE_S = 1.0               # how long a re-appeared pedal must stay before it is used (drivers need a moment)
MIN_WAIT_S = 40              # re-enumeration can be slower than on Linux


@dataclass(frozen=True)
class UsbPedal:
    pid: str                 # "0021" or "0022"
    product: str             # USB product string, as reported by the pedal itself
    port: str                # physical USB port: the same in normal and recovery mode
    session: str             # changes every time the pedal re-connects


# ------------------------------------------------------------------------------------------------ Windows device list
class _Guid(ctypes.Structure):
    _fields_ = [("data", ctypes.c_ubyte * 16)]


class _PropertyKey(ctypes.Structure):
    _fields_ = [("fmtid", _Guid), ("pid", ctypes.c_uint32)]


def _key(guid: str, pid: int) -> _PropertyKey:
    return _PropertyKey(_Guid((ctypes.c_ubyte * 16)(*uuid.UUID(guid).bytes_le)), pid)


PRODUCT_KEY = ("540b947e-8b40-45bc-a8a2-6a0b894cbda2", 4)       # DEVPKEY_Device_BusReportedDeviceDesc
LOCATION_KEY = ("a45c254e-df1c-4efd-8020-67d146a850e0", 15)     # DEVPKEY_Device_LocationInfo
ARRIVAL_KEY = ("83da6326-97a6-4088-9453-a1923f573b29", 102)     # DEVPKEY_Device_LastArrivalDate
# The whole device only: its interfaces ("...&MI_03\...") report their own names.
WINDOWS_ID = re.compile(r"^USB\\VID_84EF&PID_(0021|0022)\\", re.I)


def windows_pedals(instance_ids, read_property) -> list:
    """read_property(instance_id, key) -> str or None."""
    found = []
    for instance_id in instance_ids:
        match = WINDOWS_ID.match(instance_id)
        if match:
            found.append(UsbPedal(match[1], (read_property(instance_id, PRODUCT_KEY) or "").strip(),
                                  read_property(instance_id, LOCATION_KEY) or "usb",
                                  read_property(instance_id, ARRIVAL_KEY) or instance_id))
    return found


def _windows_usb() -> list:
    cm = ctypes.WinDLL("cfgmgr32")
    flags = 0x1 | 0x100                                         # this enumerator ("USB"), present devices only
    size = ctypes.c_ulong()
    if cm.CM_Get_Device_ID_List_SizeW(ctypes.byref(size), "USB", flags):
        raise OSError("Windows could not list the USB devices")
    ids = ctypes.create_unicode_buffer(size.value)
    if cm.CM_Get_Device_ID_ListW("USB", ids, size, flags):
        raise OSError("Windows could not list the USB devices")

    def read_property(instance_id, key):
        node = ctypes.c_uint32()
        if cm.CM_Locate_DevNodeW(ctypes.byref(node), ctypes.c_wchar_p(instance_id), 0):
            return None
        kind, length = ctypes.c_uint32(), ctypes.c_ulong(1024)
        data = (ctypes.c_ubyte * 1024)()
        if cm.CM_Get_DevNode_PropertyW(node, ctypes.byref(_key(*key)), ctypes.byref(kind), data, ctypes.byref(length), 0):
            return None
        raw = bytes(data[:length.value])
        if kind.value == 0x12:                                  # DEVPROP_TYPE_STRING
            return raw.decode("utf-16-le").split("\0", 1)[0]
        return raw.hex()

    return windows_pedals(ids[:].split("\0"), read_property)


# ------------------------------------------------------------------------------------------------ macOS device list
def mac_pedals(ioreg_plist: bytes) -> list:
    if not ioreg_plist.strip():
        return []
    found, pending = [], [plistlib.loads(ioreg_plist)]
    while pending:
        entry = pending.pop()
        if isinstance(entry, list):
            pending.extend(entry)
            continue
        pending.extend(entry.get("IORegistryEntryChildren", []))
        pid = entry.get("idProduct")
        if entry.get("idVendor") == VENDOR_ID and pid in (0x21, 0x22):
            product = entry.get("USB Product Name") or entry.get("kUSBProductString") or ""
            found.append(UsbPedal(f"{pid:04x}", product.strip(), f"{entry.get('locationID', 0):08x}",
                                  str(entry.get("sessionID") or entry.get("IORegistryEntryID"))))
    return found


def _mac_usb() -> list:
    result = subprocess.run(["/usr/sbin/ioreg", "-p", "IOUSB", "-l", "-a"], capture_output=True, timeout=10)
    if result.returncode:
        raise OSError("macOS could not list the USB devices")
    return mac_pedals(result.stdout)


def usb_pedals() -> list:
    return _windows_usb() if sys.platform == "win32" else _mac_usb()


# ------------------------------------------------------------------------------------------------ MIDI ports
def pick_port(names, product: str):
    """The one port that belongs to the pedal, or None if there is none or it is ambiguous."""
    matches = [n for n in names if product and product.lower() in n.lower()]
    matches = matches or [n for n in names if PORT_PATTERN.search(n)]
    if len(matches) > 1:
        matches = [n for n in matches if not SECOND_PORT.match(n)]
    return matches[0] if len(matches) == 1 else None


class _System:
    """The USB list and the MIDI library; tests replace both."""

    def __init__(self, usb=usb_pedals, rtmidi=None):
        self.usb = usb
        self._rtmidi = rtmidi
        self._probes = None
        self.lock = threading.Lock()

    @property
    def rtmidi(self):
        if self._rtmidi is None:
            import rtmidi
            self._rtmidi = rtmidi
        return self._rtmidi

    def port_names(self) -> tuple:
        with self.lock:
            if self._probes is None:      # kept alive: macOS only reports new ports to a program that already uses MIDI
                self._probes = self.rtmidi.MidiIn(), self.rtmidi.MidiOut()
            return tuple(p.get_ports() for p in self._probes)


_system = _System()


def pedals_without_midi() -> list:
    """Pedals visible on USB (for a helpful message when no MIDI port can be matched)."""
    return _system.usb()


def install(updater, system: _System | None = None):
    """Replace the platform-specific names in the updater module."""
    global _system
    if system is not None:
        _system = system

    def discover(port=None):
        pedals = _system.usb()
        inputs, outputs = _system.port_names() if pedals else ([], [])
        devices = []
        for pedal in pedals:
            if port is not None and port != pedal.port:
                continue
            midi = None
            if len(pedals) == 1:          # MIDI ports cannot be told apart between two pedals
                pair = pick_port(inputs, pedal.product), pick_port(outputs, pedal.product)
                if None in pair:
                    continue              # like Linux: a pedal without its MIDI port is not ready yet
                midi = pair
            devices.append(updater.Device(pedal.port, pedal.session, midi, pedal.pid, pedal.product))
        return devices

    def wait_for_device(previous, pid, product=None, timeout=25, settle=0):
        end = time.monotonic() + max(timeout, MIN_WAIT_S)
        settle = max(settle, SETTLE_S)
        seen = None
        while time.monotonic() < end:
            for device in updater.discover(previous.port):
                if (device.pid == pid and device.number != previous.number
                        and (product is None or device.product == product) and device.midi is not None):
                    now = time.monotonic()
                    if device != seen:
                        seen, since = device, now
                    if now - since >= settle:
                        return device
                    break
            else:
                seen = None
            time.sleep(0.2)
        raise TimeoutError(f"The pedal did not come back on USB ({pid})")

    class Midi:
        """The same interface as the updater's Linux class."""

        def __init__(self, device):
            self.device = device
            self.frame = bytearray()
            self.messages = deque()
            self.chunks = queue.Queue()
            self.ports = []

        def __enter__(self):
            if self.device.midi is None:
                raise OSError(errno.ENODEV, "The pedal's MIDI port is not available")
            try:
                source, target = _system.rtmidi.MidiIn(), _system.rtmidi.MidiOut()
                self.ports = [source, target]
                source.ignore_types(sysex=False, timing=True, active_sense=True)
                source.set_callback(lambda event, _=None: self.chunks.put(bytes(event[0])))
                source.open_port(source.get_ports().index(self.device.midi[0]))
                target.open_port(target.get_ports().index(self.device.midi[1]))
                self.output = target
            except Exception as error:                     # noqa: BLE001 - the library raises its own types
                self.__exit__()
                raise OSError(errno.EBUSY, "Could not open the pedal's MIDI port. Close the GP-100 app and other MIDI "
                                           f"software, then try again. ({error})") from error
            return self

        def __exit__(self, *_):
            for port in self.ports:
                try:
                    port.close_port()
                    port.delete()
                except Exception:                          # noqa: BLE001 - the device may already be gone
                    pass
            self.ports = []

        def _check_connected(self):
            if not any(p.port == self.device.port and p.session == self.device.number for p in _system.usb()):
                raise OSError(errno.ENODEV, "Pedal disconnected")

        def send(self, message, timeout=5):
            try:
                self.output.send_message(bytes(message))
            except Exception as error:                     # noqa: BLE001
                self._check_connected()
                raise OSError(errno.EIO, f"USB MIDI write failed ({error})") from error

        def receive(self, matches, timeout):
            end = time.monotonic() + timeout
            while True:
                while self.messages:
                    message = self.messages.popleft()
                    if matches(message):
                        return message
                remaining = end - time.monotonic()
                if remaining <= 0:
                    break
                try:
                    data = self.chunks.get(timeout=remaining)
                except queue.Empty:
                    break
                for byte in data:                          # the updater's framing: long messages may arrive in pieces
                    if byte == 0xf0:
                        self.frame[:] = b"\xf0"
                    elif byte == 0xf7 and self.frame:
                        self.messages.append(bytes(self.frame) + updater.END)
                        self.frame.clear()
                    elif byte < 0x80 and self.frame and len(self.frame) < 1024:
                        self.frame.append(byte)
                    elif byte < 0xf8:
                        self.frame.clear()
            self._check_connected()                        # a silent port may mean the pedal re-connected
            raise TimeoutError("Pedal did not reply")

        def exchange(self, request, matches, timeout=3):
            self.send(request)
            return self.receive(matches, timeout)

    def write_private_file(path: Path, *parts):
        """Windows cannot replace an open file or sync a folder, so: write, sync, close, then rename into place."""
        handle, name = tempfile.mkstemp(dir=path.parent)
        temporary = Path(name)
        try:
            with os.fdopen(handle, "wb") as scratch:
                for part in parts:
                    scratch.write(part)
                scratch.flush()
                os.fsync(scratch.fileno())
            os.replace(temporary, path)
        finally:
            temporary.unlink(missing_ok=True)

    updater.discover = discover
    updater.wait_for_device = wait_for_device
    updater.Midi = Midi
    updater.write_private_file = write_private_file
    return updater
