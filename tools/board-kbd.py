#!/usr/bin/env python3
"""board-kbd.py — what the keyboard polls take from core 1, and the frames
left to it (hardware-notes.md §6.4), over SWD alone, on a PicoCalc with PKB2.

    tools/board-kbd.py before.elf after.elf before.elf after.elf

Each image is flashed and left at BASIC's prompt; then the whole text
screen changes colour every time round a loop, and 80 columns scroll,
both at 1.79 MHz. Core 1's counters (g_c1, src/port/handoff.h) are read
at each end of 20 s of each, with both cores running, against the
board's own timer. The programs are typed as raw PKB2 events written into
kbd.c's ring. Name the images in turn to tell the change from the drift
of a sitting, and touch no key while it runs. Results go to out/kbd/ too.

The PicoCalc must be on, the ROM in /coco/roms/, and nothing else using
the Debug Probe.
"""

import glob
import os
import re
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SECONDS = 20
TIMER = 0x400B0028                  # RP2350 TIMER0's TIMERAWL
RING = 64                           # COCO3_KEY_RING
PRESS, RELEASE, SHIFT = 0x1100, 0x1300, 0xA2   # kbd.c's KBD_NATIVE | state
SHIFTED = {"(": "9", ")": "0", ":": ";", '"': "'"}

FIELDS = {"polls": "g_c1.polls", "poll_us": "g_c1.poll_us", "presents": "g_c1.presents",
          "rows": "g_c1.rows", "busy_us": "g_c1.busy_us", "dropped": "g_pool.dropped",
          "poll_max_us": "g_c1.poll_max_us", "version": "g_c1.sb_version",
          "i2c_errors": "'southbridge.c'::s_errors",
          "head": "'kbd.c'::s_head", "ring": "'kbd.c'::s_ring"}


def newest(pattern):
    found = sorted(glob.glob(os.path.expanduser(pattern)))
    if not found:
        sys.exit("board-kbd.py: nothing at " + pattern)
    return found[-1]


def addresses(elf):
    gdb = newest("~/.pico-sdk/toolchain/*/bin/arm-none-eabi-gdb")
    args = [gdb, "-batch", elf]
    for e in FIELDS.values():
        args += ["-ex", "printf \"%%#x\\n\", (unsigned)&%s" % e]
    r = subprocess.run(args, capture_output=True, text=True)
    got = re.findall(r"^0x[0-9a-f]+$", r.stdout, re.M)
    if len(got) != len(FIELDS):
        sys.exit("board-kbd.py: symbols missing from %s\n%s" % (elf, r.stderr))
    return {k: int(a, 16) for k, a in zip(FIELDS, got)}


def openocd(tcl):
    exe = newest("~/.pico-sdk/openocd/*/openocd")
    r = subprocess.run([exe, "-s", os.path.join(os.path.dirname(exe), "scripts"),
                        "-f", "interface/cmsis-dap.cfg", "-f", "target/rp2350.cfg",
                        "-c", "adapter speed 5000", "-c", "init", "-c", tcl, "-c", "shutdown"],
                       capture_output=True, text=True, timeout=30)
    return r.stdout + r.stderr


def sample(at):
    names = [k for k in FIELDS if k != "ring"]
    reads = " ".join("[read_memory 0x%x 32 1]" % a for a in [TIMER] + [at[k] for k in names])
    text = openocd('echo "SWD %s"' % reads)
    m = re.search(r"^SWD ((?:0x[0-9a-f]+ ?)+)$", text, re.M)
    if not m:
        sys.exit("board-kbd.py: no read from the target:\n" + text)
    return dict(zip(["us"] + names, (int(v, 16) for v in m.group(1).split())))


def type_text(at, text):
    """A few characters a write, each whole: the ring's index moves last, and
    only if core 1 has not moved it meanwhile."""
    for i in range(0, len(text), 5):
        ev = []
        for ch in text[i:i + 5]:
            code = ord("\n" if ch == "\r" else SHIFTED.get(ch, ch))
            if ch == "\x1b":
                code = 0xB1
            mod = [SHIFT] if ch in SHIFTED else []
            ev += [PRESS | m for m in mod] + [PRESS | code, RELEASE | code]
            ev += [RELEASE | m for m in mod]
        for _ in range(20):
            tcl = "set h [read_memory 0x%x 32 1]; " % at["head"]
            for n, e in enumerate(ev):
                tcl += "mwh [expr {0x%x + 2 * (($h + %d) %% %d)}] 0x%x; " % (at["ring"], n, RING, e)
            tcl += ("if {[read_memory 0x%x 32 1] == $h} {mww 0x%x [expr {$h + %d}]; echo TYPED}"
                    % (at["head"], at["head"], len(ev)))
            if re.search(r"^TYPED", openocd(tcl), re.M):
                break
        else:
            sys.exit("board-kbd.py: the ring would not take the keys")
        time.sleep(1.2)


def window(at, name, out):
    a = sample(at)
    time.sleep(SECONDS)
    b = sample(at)
    d = {k: (b[k] - a[k]) % (1 << 32) for k in a}
    s = d["us"] / 1e6
    line = ("%-7s %4.1f s: %4.1f polls/s, mean %5d us, %4.1f %% of core 1; %4.1f presents/s, "
            "%5.1f rows each, presenting %4.1f %%; %4.1f frames dropped/s; i2c errors %d"
            % (name, s, d["polls"] / s, d["poll_us"] / max(d["polls"], 1), d["poll_us"] / s / 1e4,
               d["presents"] / s, d["rows"] / max(d["presents"], 1), d["busy_us"] / s / 1e4,
               d["dropped"] / s, b["i2c_errors"]))
    print(line, flush=True)
    out.write(line + "\n")


def main():
    if len(sys.argv) < 2 or sys.argv[1].startswith("-"):
        sys.exit(__doc__)
    if subprocess.run(["pgrep", "-x", "openocd"], capture_output=True).returncode == 0:
        sys.exit("board-kbd.py: an OpenOCD is already running; nothing flashed")
    awake = subprocess.Popen(["caffeinate", "-d", "-w", str(os.getpid())])
    os.makedirs(os.path.join(ROOT, "out/kbd"), exist_ok=True)
    path = os.path.join(ROOT, "out/kbd", time.strftime("%Y%m%d-%H%M%S.txt"))
    with open(path, "w") as out:
        for elf in sys.argv[1:]:
            at = addresses(elf)
            r = subprocess.run([os.path.join(ROOT, "tools/flash.sh"), elf],
                               capture_output=True, text=True)
            if "Verified OK" not in r.stdout + r.stderr:
                sys.exit("board-kbd.py: flash failed\n" + r.stdout + r.stderr)
            time.sleep(10)
            head = "== %s, MCU version %#x" % (elf, sample(at)["version"])
            print(head, flush=True)
            out.write(head + "\n")
            window(at, "idle", out)
            type_text(at, "POKE65497,0\r10 CLSRND(8):GOTO10\rRUN\r")
            window(at, "cls", out)
            type_text(at, "\x1b")
            type_text(at, 'NEW\rWIDTH80\r10 PRINT"PICO-COCO3 ";:GOTO10\rRUN\r')
            window(at, "scroll", out)
    awake.terminate()
    print("board-kbd.py: " + path)


if __name__ == "__main__":
    main()
