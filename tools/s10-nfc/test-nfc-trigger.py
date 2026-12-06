#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""
Unit tests for Galaxy S10 NFC trigger & netlink client.
"""

import struct
import unittest

import importlib.util
import os
import struct
import unittest

spec = importlib.util.spec_from_file_location(
    "s10_nfc_trigger",
    os.path.join(os.path.dirname(os.path.abspath(__file__)), "s10-nfc-trigger.py"),
)
trigger_mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(trigger_mod)

PROTOCOLS = trigger_mod.PROTOCOLS
DEFAULT_PROTOCOLS = trigger_mod.DEFAULT_PROTOCOLS
NFC_CMD_DEV_UP = trigger_mod.NFC_CMD_DEV_UP
NFC_CMD_START_POLL = trigger_mod.NFC_CMD_START_POLL
NFC_ATTR_DEVICE_INDEX = trigger_mod.NFC_ATTR_DEVICE_INDEX
NFC_ATTR_PROTOCOLS = trigger_mod.NFC_ATTR_PROTOCOLS


class TestNfcTrigger(unittest.TestCase):
    def test_protocols_bitmask(self):
        # 0xde must contain all standard tag types
        self.assertTrue(DEFAULT_PROTOCOLS & (1 << 1))  # Jewel
        self.assertTrue(DEFAULT_PROTOCOLS & (1 << 2))  # Mifare
        self.assertTrue(DEFAULT_PROTOCOLS & (1 << 3))  # Felica
        self.assertTrue(DEFAULT_PROTOCOLS & (1 << 4))  # ISO14443-A
        self.assertTrue(DEFAULT_PROTOCOLS & (1 << 6))  # ISO14443-B
        self.assertTrue(DEFAULT_PROTOCOLS & (1 << 7))  # ISO15693
        self.assertFalse(DEFAULT_PROTOCOLS & (1 << 5)) # NFC-DEP (P2P omitted from tag poll)

    def test_dev_up_payload_format(self):
        dev_idx = 0
        attr = struct.pack("HHI", 8, NFC_ATTR_DEVICE_INDEX, dev_idx)
        self.assertEqual(len(attr), 8)
        a_len, a_type, val = struct.unpack("HHI", attr)
        self.assertEqual(a_len, 8)
        self.assertEqual(a_type, NFC_ATTR_DEVICE_INDEX)
        self.assertEqual(val, 0)

    def test_start_poll_payload_format(self):
        dev_idx = 0
        attr_idx = struct.pack("HHI", 8, NFC_ATTR_DEVICE_INDEX, dev_idx)
        attr_proto = struct.pack("HHI", 8, NFC_ATTR_PROTOCOLS, DEFAULT_PROTOCOLS)
        payload = attr_idx + attr_proto
        self.assertEqual(len(payload), 16)

        idx_len, idx_type, idx_val = struct.unpack("HHI", payload[:8])
        proto_len, proto_type, proto_val = struct.unpack("HHI", payload[8:16])
        self.assertEqual(idx_val, 0)
        self.assertEqual(proto_val, 0xde)

    def test_stop_poll_already_idle(self):
        client = object.__new__(trigger_mod.NfcNetlinkClient)
        client.send_cmd = lambda cmd, attrs, ack=True: -22
        self.assertEqual(client.stop_poll(0), 0)

        client.send_cmd = lambda cmd, attrs, ack=True: -5
        self.assertEqual(client.stop_poll(0), -5)


if __name__ == "__main__":
    unittest.main()
