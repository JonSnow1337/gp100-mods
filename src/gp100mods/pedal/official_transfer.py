"""Send firmware to the pedal's recovery program the way the official GP-100 app does.

This replaces the updater's two transfer functions; its checks, device record, backups and reconnecting are unchanged.
Recovery programs differ between pedals, and the official app is what all of them are made for: one pedal refuses to start
a transfer without the app's command 0x0B.

As seen in a USB capture of the official app (V2.1 update): before each destination it sends command 0x0B with "\\x01V210",
gives the exact data size, sends 90 bytes per packet with 0xFF filling the last one, ends each transfer with command 0x05
plus the byte 0x7B, and restarts the pedal with its vendor message instead of recovery command 0x09. (The recovery code in
OpenGP100 author's flash dump ignores 0x0B and the 0x7B, and restarts on that vendor message.)
"""
from __future__ import annotations

import struct

ANNOUNCE = 0x0B
ANNOUNCE_DATA = b"\x01V210"
END_DATA = b"\x7b"
PACKET_BYTES = 90


def install(updater):
    """Replace the transfer functions in the updater module."""

    def restart_like_the_official_app(midi):
        """The updater ends with recovery command 0x09; send the official app's message instead."""
        if getattr(midi, "official_restart", False):
            return
        send = midi.send

        def official_send(message, *args, **kwargs):
            if message == updater.recovery_message(9):
                message = updater.vendor_message(updater.STOCK_ENTER_RECOVERY)
            return send(message, *args, **kwargs)

        midi.send = official_send                      # only ever a recovery connection: that is where transfers happen
        midi.official_restart = True

    def begin_transfer(midi, destination, name, size, address, limit):
        sectors = (size + updater.SECTOR_BYTES - 1) // updater.SECTOR_BYTES
        updater.require(size > 0 and address + sectors * updater.SECTOR_BYTES <= limit,
                        f"{name} would overlap a protected flash region")
        count = (size + PACKET_BYTES - 1) // PACKET_BYTES
        restart_like_the_official_app(midi)
        midi.send(updater.recovery_message(ANNOUNCE, ANNOUNCE_DATA))
        updater.require(updater.recovery_reply(midi, 0x7f, bytes([destination])) == bytes([destination]),
                        f"could not select {name} for transfer")
        updater.expect_ack(midi, 2, updater.encode(struct.pack(">II", size, count)), timeout=10)
        return size, count

    def transfer(midi, destination, name, payload, address, limit, log):
        _, count = updater.begin_transfer(midi, destination, name, len(payload), address, limit)
        payload = payload.ljust(count * PACKET_BYTES, b"\xff")
        for i in range(count):
            nibbles = updater.encode(payload[i * PACKET_BYTES:(i + 1) * PACKET_BYTES])
            updater.expect_ack(midi, 4, bytes([i & 127]) + nibbles + updater.NIBBLES[sum(nibbles) % 256])
            if i == 0 or (i + 1) % 2048 == 0 or i + 1 == count:
                log(f"{name}: {i + 1}/{count} packets")
        updater.expect_ack(midi, 5, END_DATA)

    updater.begin_transfer = begin_transfer
    updater.transfer = transfer
    return updater
