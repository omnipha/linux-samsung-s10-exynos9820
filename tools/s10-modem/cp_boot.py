#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Event-polled Shannon S5000AP CP boot and SBD link bring-up via s10cp debugfs."""
import argparse
import importlib.util
import os
import struct
import sys
import time

DBG = '/sys/kernel/debug/s10cp'
IPC_OFF = 0xb200000
RB_PTRS_OFF = IPC_OFF + 0x18          # a2c_head, a2c_tail, c2a_head, c2a_tail (4x u32)
RB_C2A_BASE = IPC_OFF + 0x200000
BOOT_FRAME_HDR = b'\xfc\xd7\x08\x00'
SBD_MAGIC = struct.pack('<2I', 0xAA, 1)
CP_INIT_START = 0x000000c1
CP_PHONE_START = 0x000000c8


def _load_radio_fn():
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'load-radio.py')
    spec = importlib.util.spec_from_file_location('load_radio_mod', path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod.load_radio


def ctl_cmd(ctl_fd, cmd):
    """Send a synchronous control command to s10cp/ctl."""
    os.write(ctl_fd, (cmd + '\n').encode('ascii'))


def read_ptrs(shm_fd):
    """Return (a2c_head, a2c_tail, c2a_head, c2a_tail) from boot ring header."""
    return struct.unpack('<4I', os.pread(shm_fd, 16, RB_PTRS_OFF))


def read_mbox(mbox_path):
    """Return (issr1, intsr0, issr3) parsed from s10cp/mbox."""
    with open(mbox_path, 'r', encoding='ascii') as f:
        parts = f.read().split()
    if len(parts) != 3:
        raise ValueError(f'unexpected mbox contents: {parts!r}')
    return tuple(int(p, 16) for p in parts)


def wait_boot_ack(shm_fd, ctl_fd, expected_c2a_head, expected_code,
                  resend_cmd=None, timeout=5.0, poll_s=0.005):
    """Poll C2A boot ring until expected_c2a_head is written and verify reply code."""
    t0 = time.monotonic()
    deadline = t0 + timeout
    last_send = t0
    while True:
        now = time.monotonic()
        a2c_h, a2c_t, c2a_h, c2a_t = read_ptrs(shm_fd)
        if c2a_h >= expected_c2a_head:
            frame = os.pread(shm_fd, 8, RB_C2A_BASE + expected_c2a_head - 8)
            if frame[:4] != BOOT_FRAME_HDR:
                raise RuntimeError(f'bad boot frame hdr {frame[:4].hex()}')
            code = struct.unpack_from('<I', frame, 4)[0]
            if code != expected_code:
                raise RuntimeError(
                    f'expected boot ack {expected_code:#x}, got {code:#x}')
            ctl_cmd(ctl_fd, 'recv')
            return (now - t0) * 1000.0
        if resend_cmd and a2c_h == 0 and (now - last_send) >= 0.05:
            ctl_cmd(ctl_fd, resend_cmd)
            last_send = now
        if now >= deadline:
            ctl_cmd(ctl_fd, 'status')
            ctl_cmd(ctl_fd, 'recv')
            raise TimeoutError(
                f'timeout waiting for {expected_code:#x} '
                f'(a2c={a2c_h}/{a2c_t}, c2a={c2a_h}/{c2a_t})')
        time.sleep(poll_s)


def wait_issr1(mbox_path, target=CP_INIT_START, timeout=15.0, poll_s=0.01):
    """Poll s10cp/mbox until ISSR1 equals target."""
    t0 = time.monotonic()
    deadline = t0 + timeout
    last = None
    while True:
        issr1, intsr0, issr3 = read_mbox(mbox_path)
        last = (issr1, intsr0, issr3)
        if issr1 == target:
            return (time.monotonic() - t0) * 1000.0, last
        if time.monotonic() >= deadline:
            raise TimeoutError(
                f'timeout waiting for ISSR1={target:#010x}; last={last!r}')
        time.sleep(poll_s)


def _default_log(msg):
    print(msg, flush=True)


def observe_sbd_window(shm_fd, mbox_path, duration_s, poll_s=0.005, log=_default_log):
    """Observe and log any mbox/IPC-ctrl changes after irq 0xcd for duration_s."""
    t0 = time.monotonic()
    deadline = t0 + duration_s
    prev_mb = read_mbox(mbox_path)
    prev_ctrl = os.pread(shm_fd, 64, IPC_OFF)
    log(f'sbd_observe +0.0ms mbox={prev_mb[0]:08x}/{prev_mb[1]:08x}/{prev_mb[2]:08x}')
    while True:
        now = time.monotonic()
        if now >= deadline:
            break
        mb = read_mbox(mbox_path)
        ctrl = os.pread(shm_fd, 64, IPC_OFF)
        ms = (now - t0) * 1000.0
        if mb != prev_mb:
            log(f'sbd_observe +{ms:.1f}ms mbox={mb[0]:08x}/{mb[1]:08x}/{mb[2]:08x}')
            prev_mb = mb
        if ctrl != prev_ctrl:
            log(f'sbd_observe +{ms:.1f}ms ctrl_head={ctrl[:32].hex()}')
            prev_ctrl = ctrl
        time.sleep(min(poll_s, max(0.0, deadline - time.monotonic())))


def run_boot2(dbg=DBG, radio_path='/dev/disk/by-partlabel/radio', log=_default_log):
    """Execute stage-1 radio load, CP power/auth, and polled boot2 handshake."""
    t_start = time.monotonic()
    load_radio = _load_radio_fn()
    load_radio(radio_path=radio_path, dbg=dbg + '/')
    t_load = (time.monotonic() - t_start) * 1000.0

    ctl_fd = os.open(os.path.join(dbg, 'ctl'), os.O_WRONLY)
    shm_fd = os.open(os.path.join(dbg, 'shm'), os.O_RDWR)
    mbox_path = os.path.join(dbg, 'mbox')
    try:
        t_stage1 = time.monotonic()
        for cmd in ('mbox', 'zero', 'pktproc'):
            ctl_cmd(ctl_fd, cmd)
        os.pwrite(shm_fd, b'TOOB', IPC_OFF)
        for cmd in ('ctrl', 'pwr', 'auth', 'cfg'):
            ctl_cmd(ctl_fd, cmd)
        t_cfg = time.monotonic()
        log(f'boot2 timing: load={t_load:.1f}ms stage1={(t_cfg - t_stage1) * 1000.0:.1f}ms')

        ctl_cmd(ctl_fd, 'send 0x900d')
        dt_a00d = wait_boot_ack(shm_fd, ctl_fd, 8, 0x0000a00d,
                                resend_cmd='send 0x900d', timeout=5.0)
        ctl_cmd(ctl_fd, 'send 0x9f00')
        dt_af00 = wait_boot_ack(shm_fd, ctl_fd, 16, 0x0000af00, timeout=5.0)
        dt_c1, mb = wait_issr1(mbox_path, CP_INIT_START, timeout=15.0)
        ctl_cmd(ctl_fd, 'status')
        log(f'boot2 timing: 0xa00d={dt_a00d:.1f}ms 0xaf00={dt_af00:.1f}ms '
            f'0xc1={dt_c1:.1f}ms total={(time.monotonic() - t_start) * 1000.0:.1f}ms '
            f'mbox={mb[0]:08x}/{mb[1]:08x}/{mb[2]:08x}')
    finally:
        os.close(shm_fd)
        os.close(ctl_fd)


def sbd_initialized(shm_fd):
    """Return True when SBD magic (0xAA, 1) is already present in shared memory."""
    return os.pread(shm_fd, 8, IPC_OFF) == SBD_MAGIC


def ensure_irq_on(dbg=DBG, evt_path='/dev/s10modem-evt', log=_default_log):
    """Ensure /dev/s10modem-evt exists by issuing irq_on on s10cp/ctl if absent."""
    if os.path.exists(evt_path):
        return False
    ctl_fd = os.open(os.path.join(dbg, 'ctl'), os.O_WRONLY)
    try:
        ctl_cmd(ctl_fd, 'irq_on')
    finally:
        os.close(ctl_fd)
    log(f'sbd: enabled {evt_path} via irq_on')
    return True


def run_sbd(dbg=DBG, settle_s=0.0, observe=False, wait_c8=True,
            evt_path='/dev/s10modem-evt', log=_default_log):
    """Complete stage-2 SBD descriptor setup, CP handshake, and mailbox IRQ arming."""
    t_start = time.monotonic()
    shm_fd = os.open(os.path.join(dbg, 'shm'), os.O_RDWR)
    if sbd_initialized(shm_fd):
        os.close(shm_fd)
        log('sbd: link already active (magic ok), skipping initsbd')
        ensure_irq_on(dbg=dbg, evt_path=evt_path, log=log)
        return
    ctl_fd = os.open(os.path.join(dbg, 'ctl'), os.O_WRONLY)
    mbox_path = os.path.join(dbg, 'mbox')
    try:
        dt_c1, mb = wait_issr1(mbox_path, CP_INIT_START, timeout=10.0)
        log(f'sbd: ISSR1=0x{mb[0]:08x} ready in {dt_c1:.1f}ms')
        ctl_cmd(ctl_fd, 'mbrx')
        ctl_cmd(ctl_fd, 'initsbd')
        ctl_cmd(ctl_fd, 'irq 0xcd')
        if observe:
            observe_sbd_window(shm_fd, mbox_path, settle_s, log=log)
        else:
            if wait_c8:
                dt_c8, mb_c8 = wait_issr1(
                    mbox_path, CP_PHONE_START, timeout=5.0, poll_s=0.005)
                log(f'sbd: ISSR1=0x{mb_c8[0]:08x} phone_start in {dt_c8:.1f}ms')
            if settle_s > 0:
                time.sleep(settle_s)
        os.pwrite(shm_fd, b'\x00' * 0x3f8, IPC_OFF + 8)
        ctl_cmd(ctl_fd, 'magic')
        ctl_cmd(ctl_fd, 'irq 0xc2')
        ctl_cmd(ctl_fd, 'irq_on')
        log(f'sbd timing: total={(time.monotonic() - t_start) * 1000.0:.1f}ms')
    finally:
        os.close(shm_fd)
        os.close(ctl_fd)


def main():
    p = argparse.ArgumentParser(description='S10 Shannon CP boot/SBD helper')
    p.add_argument('--dbg', default=DBG)
    sub = p.add_subparsers(dest='cmd', required=True)

    p_b2 = sub.add_parser('boot2')
    p_b2.add_argument('--radio', default='/dev/disk/by-partlabel/radio')

    p_sbd = sub.add_parser('sbd')
    p_sbd.add_argument('--settle', type=float, default=0.0)
    p_sbd.add_argument('--observe', action='store_true')
    p_sbd.add_argument('--no-wait-c8', action='store_true')
    p_sbd.add_argument('--evt-path', default='/dev/s10modem-evt')

    p_irq = sub.add_parser('irq-on')
    p_irq.add_argument('--evt-path', default='/dev/s10modem-evt')

    args = p.parse_args()
    if args.cmd == 'boot2':
        run_boot2(dbg=args.dbg, radio_path=args.radio)
    elif args.cmd == 'sbd':
        run_sbd(dbg=args.dbg, settle_s=args.settle,
                observe=args.observe, wait_c8=not args.no_wait_c8,
                evt_path=args.evt_path)
    elif args.cmd == 'irq-on':
        ensure_irq_on(dbg=args.dbg, evt_path=args.evt_path)


if __name__ == '__main__':
    main()
