#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""
Galaxy S10 (beyond2lte / Exynos 9820) NFC Userspace Trigger & Polling Daemon.

Automates:
1. Verification and loading of the s10-nfc-clkout PMU helper (PMU 0xa0c clock-out enable).
2. Verification of /sys/class/nfc/nfc0 device registration.
3. Powering up the NFC controller via Generic Netlink (NFC_CMD_DEV_UP / NCI CORE RESET & INIT).
4. Initiating target polling via Generic Netlink (NFC_CMD_START_POLL with protocols 0xde).
5. Monitoring Generic Netlink multicast events ("events") for tag discovery (NFC_EVENT_TARGETS_FOUND).
6. Graceful teardown (NFC_CMD_STOP_POLL, NFC_CMD_DEV_DOWN) on SIGTERM / SIGINT.

Logs all state transitions and detected tag UIDs directly to stdout/journal.
"""

import argparse
import errno
import os
import select
import signal
import socket
import struct
import subprocess
import sys
import time

# Netlink / Generic Netlink Constants
NETLINK_GENERIC = 16
GENL_ID_CTRL = 0x10

CTRL_CMD_GETFAMILY = 3
CTRL_ATTR_FAMILY_ID = 1
CTRL_ATTR_FAMILY_NAME = 2
CTRL_ATTR_MCAST_GROUPS = 7
CTRL_ATTR_MCAST_GRP_NAME = 1
CTRL_ATTR_MCAST_GRP_ID = 2

NLM_F_REQUEST = 1
NLM_F_ACK = 4
NLM_F_DUMP = 0x300

NLMSG_ERROR = 2
NLMSG_DONE = 3

SOL_NETLINK = 270
NETLINK_ADD_MEMBERSHIP = 1

# NFC Generic Netlink Commands (linux/nfc.h)
NFC_CMD_GET_DEVICE = 1
NFC_CMD_DEV_UP = 2
NFC_CMD_DEV_DOWN = 3
NFC_CMD_START_POLL = 6
NFC_CMD_STOP_POLL = 7
NFC_CMD_GET_TARGET = 8
NFC_EVENT_TARGETS_FOUND = 9
NFC_EVENT_DEVICE_ADDED = 10
NFC_EVENT_DEVICE_REMOVED = 11
NFC_EVENT_TARGET_LOST = 12

# NFC Netlink Attributes
NFC_ATTR_DEVICE_INDEX = 1
NFC_ATTR_DEVICE_NAME = 2
NFC_ATTR_PROTOCOLS = 3
NFC_ATTR_TARGET_INDEX = 4
NFC_ATTR_TARGET_SENS_RES = 5
NFC_ATTR_TARGET_SEL_RES = 6
NFC_ATTR_TARGET_NFCID1 = 7
NFC_ATTR_TARGET_SENSB_RES = 8
NFC_ATTR_TARGET_SENSF_RES = 9
NFC_ATTR_DEVICE_POWERED = 12
NFC_ATTR_IM_PROTOCOLS = 13

# Protocol masks
PROTOCOLS = {
    (1 << 1): "Jewel (Topaz)",
    (1 << 2): "Mifare (ISO14443-A)",
    (1 << 3): "Felica (JIS 6319-4)",
    (1 << 4): "ISO14443-A",
    (1 << 5): "NFC-DEP (P2P)",
    (1 << 6): "ISO14443-B",
    (1 << 7): "ISO15693 (Vicinity)",
}
DEFAULT_PROTOCOLS = 0xde  # Jewel, Mifare, Felica, ISO14443-A, ISO14443-B, ISO15693


def log(msg):
    ts = time.strftime("%Y-%m-%d %H:%M:%S")
    print(f"[{ts}] s10-nfc-trigger: {msg}", flush=True)


def ensure_clkout_module():
    """Ensure PMU 0xa0c (CLKOUT1 / OSC_NFC) is enabled via CCF or s10-nfc-clkout."""
    ccf_enable_count = "/sys/kernel/debug/clk/clkout1/clk_enable_count"
    if os.path.exists(ccf_enable_count):
        try:
            with open(ccf_enable_count, "r") as f:
                cnt = int(f.read().strip())
            if cnt > 0:
                log(f"CCF clkout1 already active (clk_enable_count={cnt}); skipping s10-nfc-clkout")
                return
        except Exception:
            pass

    mod_path = "/sys/module/s10_nfc_clkout"
    if not os.path.exists(mod_path):
        log("s10_nfc_clkout module not loaded; attempting to load...")
        try:
            subprocess.run(["modprobe", "s10-nfc-clkout"], check=True)
            log("modprobe s10-nfc-clkout succeeded")
        except Exception as e:
            # Fall back to local build or out-of-tree staging path
            candidates = [
                "/lib/modules/{}/kernel/drivers/s10-nfc-clkout.ko".format(os.uname().release),
                os.path.join(os.path.dirname(os.path.abspath(__file__)), "s10-nfc-clkout.ko"),
                os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../out/staging/lib/modules/{}/kernel/drivers/s10-nfc-clkout.ko".format(os.uname().release)),
            ]
            loaded = False
            for c in candidates:
                if os.path.exists(c):
                    try:
                        subprocess.run(["insmod", c], check=True)
                        log(f"insmod {c} succeeded")
                        loaded = True
                        break
                    except Exception as err:
                        log(f"insmod {c} failed: {err}")
            if not loaded and not os.path.exists(mod_path):
                log(f"WARNING: Could not load s10-nfc-clkout module: {e}")

    # Check disable parameter (bit 0 of PMU 0xa0c: N/0 = enabled, Y/1 = disabled)
    param_disable = os.path.join(mod_path, "parameters", "disable")
    if os.path.exists(param_disable):
        with open(param_disable, "r") as f:
            val = f.read().strip()
        log(f"s10_nfc_clkout loaded (PMU 0xa0c disable={val}, ON)")
    else:
        log("s10_nfc_clkout module status verified")


def wait_for_nfc_device(dev_idx=0, timeout=10.0):
    """Wait for /sys/class/nfc/nfc{dev_idx} to appear in sysfs."""
    sysfs_path = f"/sys/class/nfc/nfc{dev_idx}"
    start = time.time()
    while time.time() - start < timeout:
        if os.path.exists(sysfs_path):
            log(f"NFC sysfs device {sysfs_path} found")
            return True
        time.sleep(0.5)
    log(f"ERROR: Timed out waiting for {sysfs_path}")
    return False


class NfcNetlinkClient:
    """Generic Netlink client for Linux NFC subsystem."""

    def __init__(self):
        self.sock = socket.socket(socket.AF_NETLINK, socket.SOCK_RAW, NETLINK_GENERIC)
        self.sock.bind((0, 0))
        self.seq = 1
        self.pid = os.getpid()
        self.family_id = None
        self.events_mcast_id = None
        self._resolve_family()

    def _resolve_family(self):
        """Query Generic Netlink controller for 'nfc' family ID and multicast groups."""
        family_name = b"nfc\x00"
        attr_len = 4 + len(family_name)
        pad = (4 - (len(family_name) % 4)) % 4
        attr = struct.pack("HH", attr_len, CTRL_ATTR_FAMILY_NAME) + family_name + (b"\x00" * pad)

        genlhdr = struct.pack("BBH", CTRL_CMD_GETFAMILY, 1, 0)
        nlmsghdr = struct.pack("IHHII", 16 + 4 + len(attr), GENL_ID_CTRL, NLM_F_REQUEST, self.seq, self.pid)
        self.seq += 1

        self.sock.send(nlmsghdr + genlhdr + attr)
        reply = self.sock.recv(4096)
        nl_len, nl_type, nl_flags, nl_seq, nl_pid = struct.unpack("IHHII", reply[:16])

        if nl_type == NLMSG_ERROR:
            err = struct.unpack("i", reply[16:20])[0]
            raise RuntimeError(f"Failed to resolve NFC generic netlink family: errno {err}")

        attrs = reply[20:nl_len]
        offset = 0
        while offset < len(attrs):
            a_len, a_type = struct.unpack("HH", attrs[offset:offset+4])
            a_data = attrs[offset+4:offset+a_len]
            if a_type == CTRL_ATTR_FAMILY_ID:
                self.family_id = struct.unpack("H", a_data[:2])[0]
            elif a_type == CTRL_ATTR_MCAST_GROUPS:
                grp_off = 0
                while grp_off < len(a_data):
                    g_len, g_type = struct.unpack("HH", a_data[grp_off:grp_off+4])
                    g_data = a_data[grp_off+4:grp_off+g_len]
                    n_off = 0
                    g_name, g_id = None, None
                    while n_off < len(g_data):
                        f_len, f_type = struct.unpack("HH", g_data[n_off:n_off+4])
                        f_data = g_data[n_off+4:n_off+f_len]
                        if f_type == CTRL_ATTR_MCAST_GRP_NAME:
                            g_name = f_data.rstrip(b"\x00").decode("latin1")
                        elif f_type == CTRL_ATTR_MCAST_GRP_ID:
                            g_id = struct.unpack("I", f_data[:4])[0]
                        n_off += (f_len + 3) & ~3
                    if g_name == "events":
                        self.events_mcast_id = g_id
                    grp_off += (g_len + 3) & ~3
            offset += (a_len + 3) & ~3

        if not self.family_id:
            raise RuntimeError("Could not find 'nfc' Generic Netlink family ID")
        log(f"Generic Netlink 'nfc' family resolved: id={self.family_id}, events_mcast_id={self.events_mcast_id}")

    def join_events_multicast(self):
        """Join NFC 'events' multicast group for receiving target notifications."""
        if self.events_mcast_id is not None:
            self.sock.setsockopt(SOL_NETLINK, NETLINK_ADD_MEMBERSHIP, self.events_mcast_id)
            log(f"Joined NFC events multicast group {self.events_mcast_id}")

    def send_cmd(self, cmd, attrs_bytes, ack=True):
        """Send an NFC Generic Netlink command and handle ACK / reply."""
        flags = NLM_F_REQUEST
        if ack:
            flags |= NLM_F_ACK

        genlhdr = struct.pack("BBH", cmd, 1, 0)
        nl_len = 16 + 4 + len(attrs_bytes)
        nlmsghdr = struct.pack("IHHII", nl_len, self.family_id, flags, self.seq, self.pid)
        cur_seq = self.seq
        self.seq += 1

        self.sock.send(nlmsghdr + genlhdr + attrs_bytes)
        if not ack:
            return None

        reply = self.sock.recv(4096)
        r_len, r_type, r_flags, r_seq, r_pid = struct.unpack("IHHII", reply[:16])
        if r_type == NLMSG_ERROR:
            err = struct.unpack("i", reply[16:20])[0]
            if err != 0:
                return -abs(err)
            return 0
        return reply

    def get_device(self, dev_idx=0):
        """Get NFC device information."""
        attr = struct.pack("HHI", 8, NFC_ATTR_DEVICE_INDEX, dev_idx)
        genlhdr = struct.pack("BBH", NFC_CMD_GET_DEVICE, 1, 0)
        nlmsghdr = struct.pack("IHHII", 16 + 4 + len(attr), self.family_id, NLM_F_REQUEST, self.seq, self.pid)
        self.seq += 1
        self.sock.send(nlmsghdr + genlhdr + attr)
        reply = self.sock.recv(4096)
        r_len, r_type, r_flags, r_seq, r_pid = struct.unpack("IHHII", reply[:16])
        if r_type == NLMSG_ERROR:
            err = struct.unpack("i", reply[16:20])[0]
            return None, err

        dev_name, proto_mask, powered = None, 0, False
        attrs = reply[20:r_len]
        offset = 0
        while offset < len(attrs):
            a_len, a_type = struct.unpack("HH", attrs[offset:offset+4])
            a_data = attrs[offset+4:offset+a_len]
            if a_type == NFC_ATTR_DEVICE_NAME:
                dev_name = a_data.rstrip(b"\x00").decode("latin1")
            elif a_type == NFC_ATTR_PROTOCOLS:
                proto_mask = struct.unpack("I", a_data[:4])[0]
            elif a_type == NFC_ATTR_DEVICE_POWERED:
                powered = bool(a_data[0]) if len(a_data) > 0 else False
            offset += (a_len + 3) & ~3
        return {"name": dev_name, "protocols": proto_mask, "powered": powered}, 0

    def dev_up(self, dev_idx=0):
        """Turn on the NFC device (triggers NCI reset & init)."""
        attr = struct.pack("HHI", 8, NFC_ATTR_DEVICE_INDEX, dev_idx)
        rc = self.send_cmd(NFC_CMD_DEV_UP, attr, ack=True)
        if rc == 0:
            log(f"NFC_CMD_DEV_UP succeeded on nfc{dev_idx} (NCI reset/init completed)")
            return 0
        elif rc == -errno.EALREADY:
            log(f"nfc{dev_idx} is already UP")
            return 0
        else:
            log(f"NFC_CMD_DEV_UP returned error {rc} ({errno.errorcode.get(-rc, 'UNKNOWN')})")
            return rc

    def dev_down(self, dev_idx=0):
        """Turn off the NFC device."""
        attr = struct.pack("HHI", 8, NFC_ATTR_DEVICE_INDEX, dev_idx)
        rc = self.send_cmd(NFC_CMD_DEV_DOWN, attr, ack=True)
        if rc == 0:
            log(f"NFC_CMD_DEV_DOWN succeeded on nfc{dev_idx}")
            return 0
        else:
            log(f"NFC_CMD_DEV_DOWN returned error {rc}")
            return rc

    def start_poll(self, dev_idx=0, protocols=DEFAULT_PROTOCOLS):
        """Start polling for NFC targets using the specified protocol mask."""
        attr_idx = struct.pack("HHI", 8, NFC_ATTR_DEVICE_INDEX, dev_idx)
        attr_proto = struct.pack("HHI", 8, NFC_ATTR_PROTOCOLS, protocols)
        attrs = attr_idx + attr_proto
        rc = self.send_cmd(NFC_CMD_START_POLL, attrs, ack=True)
        if rc == 0:
            proto_names = [name for mask, name in PROTOCOLS.items() if (protocols & mask)]
            log(f"NFC_CMD_START_POLL succeeded on nfc{dev_idx} (protocols 0x{protocols:02x}: {', '.join(proto_names)})")
            return 0
        elif rc == -errno.EBUSY:
            log(f"nfc{dev_idx} is already polling")
            return 0
        else:
            log(f"NFC_CMD_START_POLL returned error {rc} ({errno.errorcode.get(-rc, 'UNKNOWN')})")
            return rc

    def stop_poll(self, dev_idx=0):
        """Stop polling for NFC targets."""
        attr = struct.pack("HHI", 8, NFC_ATTR_DEVICE_INDEX, dev_idx)
        rc = self.send_cmd(NFC_CMD_STOP_POLL, attr, ack=True)
        if rc == 0:
            log(f"NFC_CMD_STOP_POLL succeeded on nfc{dev_idx}")
            return 0
        elif rc == -errno.EINVAL:
            log(f"nfc{dev_idx} is already not polling")
            return 0
        else:
            log(f"NFC_CMD_STOP_POLL returned error {rc}")
            return rc

    def dump_targets(self, dev_idx=0):
        """Dump discovered targets from the previous poll."""
        attr = struct.pack("HHI", 8, NFC_ATTR_DEVICE_INDEX, dev_idx)
        genlhdr = struct.pack("BBH", NFC_CMD_GET_TARGET, 1, 0)
        nlmsghdr = struct.pack("IHHII", 16 + 4 + len(attr), self.family_id, NLM_F_REQUEST | NLM_F_DUMP, self.seq, self.pid)
        self.seq += 1
        self.sock.send(nlmsghdr + genlhdr + attr)

        targets = []
        while True:
            reply = self.sock.recv(4096)
            r_len, r_type, r_flags, r_seq, r_pid = struct.unpack("IHHII", reply[:16])
            if r_type == NLMSG_DONE or r_type == NLMSG_ERROR:
                break
            attrs = reply[20:r_len]
            offset = 0
            target = {}
            while offset < len(attrs):
                a_len, a_type = struct.unpack("HH", attrs[offset:offset+4])
                a_data = attrs[offset+4:offset+a_len]
                if a_type == NFC_ATTR_TARGET_INDEX:
                    target["target_idx"] = struct.unpack("I", a_data[:4])[0]
                elif a_type == NFC_ATTR_TARGET_SENS_RES:
                    target["sens_res"] = hex(struct.unpack("H", a_data[:2])[0])
                elif a_type == NFC_ATTR_TARGET_SEL_RES:
                    target["sel_res"] = hex(a_data[0])
                elif a_type == NFC_ATTR_TARGET_NFCID1:
                    target["nfcid1"] = a_data.hex()
                elif a_type == NFC_ATTR_PROTOCOLS:
                    proto = struct.unpack("I", a_data[:4])[0]
                    target["protocol"] = PROTOCOLS.get(1 << proto, f"proto_{proto}")
                offset += (a_len + 3) & ~3
            if target:
                targets.append(target)
        return targets

    def run_event_loop(self, dev_idx=0, stop_event=None):
        """Monitor netlink multicast events for physical NFC tag detection."""
        log("Listening for NFC tag events on Generic Netlink multicast... (present a tag to phone)")
        self.sock.setblocking(False)
        while True:
            if stop_event and stop_event.is_set():
                break
            r, _, _ = select.select([self.sock], [], [], 1.0)
            if not r:
                continue
            try:
                data = self.sock.recv(4096)
            except BlockingIOError:
                continue
            if len(data) < 20:
                continue

            nl_len, nl_type, nl_flags, nl_seq, nl_pid = struct.unpack("IHHII", data[:16])
            genl_cmd, genl_ver, _ = struct.unpack("BBH", data[16:20])

            if genl_cmd == NFC_EVENT_TARGETS_FOUND:
                log(f"*** NFC TAG DETECTED on nfc{dev_idx}! (NFC_EVENT_TARGETS_FOUND) ***")
                try:
                    targets = self.dump_targets(dev_idx)
                    if targets:
                        for idx, t in enumerate(targets):
                            log(f"  Target #{idx}: UID={t.get('nfcid1', 'unknown')}, protocol={t.get('protocol', 'unknown')}, SENS_RES={t.get('sens_res', 'n/a')}, SEL_RES={t.get('sel_res', 'n/a')}")
                    else:
                        log("  Tag discovered (targets list returned empty)")
                except Exception as ex:
                    log(f"  Error dumping target details: {ex}")
            elif genl_cmd == NFC_EVENT_TARGET_LOST:
                log(f"NFC Tag removed from nfc{dev_idx} (NFC_EVENT_TARGET_LOST)")
            elif genl_cmd == NFC_EVENT_DEVICE_ADDED:
                log(f"NFC device added (NFC_EVENT_DEVICE_ADDED)")
            elif genl_cmd == NFC_EVENT_DEVICE_REMOVED:
                log(f"NFC device removed (NFC_EVENT_DEVICE_REMOVED)")


def main():
    parser = argparse.ArgumentParser(description="Galaxy S10 NFC Userspace Trigger & Polling Daemon")
    parser.add_argument("--dev-idx", type=int, default=0, help="NFC device index (default: 0)")
    parser.add_argument("--protocols", type=lambda x: int(x, 0), default=DEFAULT_PROTOCOLS, help="Protocol mask (default: 0xde)")
    parser.add_argument("--oneshot", action="store_true", help="Power on and start polling, then exit immediately")
    parser.add_argument("--status", action="store_true", help="Print current NFC device status and exit")
    parser.add_argument("--down", action="store_true", help="Stop polling and power down NFC controller")
    args = parser.parse_args()

    # 1. Ensure clock-out helper is loaded
    ensure_clkout_module()

    # 2. Wait for sysfs class device
    if not wait_for_nfc_device(args.dev_idx):
        sys.exit(1)

    # 3. Initialize Netlink Client
    try:
        client = NfcNetlinkClient()
    except Exception as e:
        log(f"FATAL: Netlink client initialization failed: {e}")
        sys.exit(1)

    # Query Status
    dev_info, err = client.get_device(args.dev_idx)
    if dev_info:
        log(f"nfc{args.dev_idx} status: name={dev_info['name']}, powered={dev_info['powered']}, supported_protocols=0x{dev_info['protocols']:02x}")
    if args.status:
        sys.exit(0)

    if args.down:
        client.stop_poll(args.dev_idx)
        client.dev_down(args.dev_idx)
        sys.exit(0)

    # 4. Trigger Power Up (NCI reset & init)
    rc = client.dev_up(args.dev_idx)
    if rc != 0 and rc != -errno.EALREADY:
        log(f"Warning: DEV_UP returned {rc}; will attempt START_POLL regardless")

    # 5. Start Target Polling
    rc = client.start_poll(args.dev_idx, args.protocols)
    if rc != 0 and rc != -errno.EBUSY:
        log(f"Warning: START_POLL returned {rc}")

    if args.oneshot:
        log("Oneshot trigger complete; exiting.")
        sys.exit(0)

    # 6. Join multicast and run event loop
    client.join_events_multicast()

    class StopHandler:
        def __init__(self):
            self.stop_requested = False
        def handle(self, signum, frame):
            log(f"Signal {signum} received; shutting down NFC polling...")
            self.stop_requested = True
            client.stop_poll(args.dev_idx)
            client.dev_down(args.dev_idx)
            sys.exit(0)

    handler = StopHandler()
    signal.signal(signal.SIGINT, handler.handle)
    signal.signal(signal.SIGTERM, handler.handle)

    client.run_event_loop(args.dev_idx)


if __name__ == "__main__":
    main()
