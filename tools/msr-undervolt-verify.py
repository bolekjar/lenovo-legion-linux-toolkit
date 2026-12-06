#!/usr/bin/env python3
# Verification of the voltage planes of the Intel OC mailbox (MSR 0x150): does an offset really change the voltage?
#  A) mailbox: capabilities (0x01, bit 10 voltage offset supported), write (0x11) status, read back (0x10)
#  B) effect: all CPUs at a fixed frequency under a constant load, the core voltage (MSR 0x198 bits 47:32, 1/8192 V)
#     and the package power (RAPL) with the offsets 0 and the test offset; every test between two measurements
#     with the offsets 0 (the drift of the temperature is taken out)
# Run on AC, the GUI closed: sudo python3 msr-undervolt-verify.py 2>&1 | tee msr-undervolt-verify.txt
# Takes about 3 minutes, the fans spin up. At the end (also on Ctrl+C or an error) the original offsets and frequencies
# are set again. The test offset is -40 mV at a fixed lower frequency.
import glob
import os
import signal
import struct
import sys
import time

MAILBOX = 0x150
PERF_STATUS = 0x198
TEST_MV = -40
SETTLE_S = 3
MEASURE_S = 8
PLANES = {0: "core", 1: "gpu", 2: "cache", 3: "plane3", 4: "plane4"}
CODES = {0: "success", 1: "OC locked", 2: "invalid domain", 3: "max ratio exceeded", 4: "max voltage exceeded",
         5: "OC not supported", 6: "write failed", 7: "read failed"}


def read(path):
    with open(path) as f:
        return f.read().strip()


def write(path, value):
    with open(path, "w") as f:
        f.write(str(value))


def rdmsr(register, cpu=0):
    with open("/dev/cpu/%d/msr" % cpu, "rb") as f:
        return struct.unpack("<Q", os.pread(f.fileno(), 8, register))[0]


def wrmsr(register, value, cpu=0):
    with open("/dev/cpu/%d/msr" % cpu, "wb") as f:
        os.pwrite(f.fileno(), struct.pack("<Q", value), register)


def mailbox(plane, command, data=0):
    for _ in range(200):
        if not rdmsr(MAILBOX) >> 63:
            break
        time.sleep(0.0005)
    wrmsr(MAILBOX, (1 << 63) | (plane << 40) | (command << 32) | (data & 0xFFFFFFFF))
    for _ in range(200):
        value = rdmsr(MAILBOX)
        if not value >> 63:
            return value
        time.sleep(0.0005)
    raise RuntimeError("mailbox timeout (plane %d, command %#x)" % (plane, command))


def status(value):
    return value >> 32 & 0xFF


def units(value):
    return value >> 21 & 0x7FF


def mv(raw_units):
    signed = raw_units - 0x800 if raw_units & 0x400 else raw_units
    return signed * 1000 / 1024


def to_units(millivolts):
    return round(millivolts * 1.024) & 0x7FF


def set_offset(plane, raw_units):
    """Write and read back: (write status, read status, read units)"""
    written = mailbox(plane, 0x11, raw_units << 21)
    back = mailbox(plane, 0x10)
    return status(written), status(back), units(back)


# --- state to restore
original_offsets = {}
original_freqs = {}
workers = []


def restore():
    for pid in workers:
        try:
            os.kill(pid, signal.SIGKILL)
        except OSError:
            pass
    for pid in workers:
        try:
            os.waitpid(pid, 0)
        except OSError:
            pass
    workers.clear()
    for plane, raw in original_offsets.items():
        try:
            set_offset(plane, raw)
        except Exception as error:
            print("RESTORE of the offset of plane %d failed: %s" % (plane, error))
    for path, value in original_freqs.items():
        try:
            write(path, value)
        except OSError:
            pass
    # min before max, max before min: set both again in the right order
    for path, value in original_freqs.items():
        try:
            write(path, value)
        except OSError:
            pass
    print("== restored: offsets %s, frequencies of %d CPUs"
          % ({PLANES[p]: "%.1f mV" % mv(u) for p, u in original_offsets.items()}, len(original_freqs) // 2))


def busy():
    signal.signal(signal.SIGINT, signal.SIG_IGN)   # Ctrl+C: only the parent restores
    while True:
        pass


def cpu_list(text):
    """'0-7,16' -> {0, 1, ..., 7, 16}"""
    result = set()
    for part in text.split(","):
        if "-" in part:
            first, last = part.split("-")
            result.update(range(int(first), int(last) + 1))
        elif part:
            result.add(int(part))
    return result


def measure(cpu):
    energy_path = "/sys/class/powercap/intel-rapl:0/energy_uj"
    time.sleep(SETTLE_S)
    volts, freqs = [], []
    e0, t0 = int(read(energy_path)), time.monotonic()
    end = t0 + MEASURE_S
    while time.monotonic() < end:
        volts.append((rdmsr(PERF_STATUS, cpu) >> 32 & 0xFFFF) / 8192)
        freqs.append(int(read("/sys/devices/system/cpu/cpu%d/cpufreq/scaling_cur_freq" % cpu)) / 1000)
        time.sleep(0.25)
    e1, t1 = int(read(energy_path)), time.monotonic()
    return sum(volts) / len(volts), (e1 - e0) / 1e6 / (t1 - t0), sum(freqs) / len(freqs)


def main():
    os.system("modprobe msr")

    print("== system")
    print(read("/sys/class/dmi/id/product_version"), "| BIOS", read("/sys/class/dmi/id/bios_version"))
    cpuinfo = open("/proc/cpuinfo").read().split("\n\n")[0]
    info = {key.strip(): value for key, value in (line.split(":", 1) for line in cpuinfo.splitlines() if ":" in line)}
    print(info["model name"].strip(), "| family", info["cpu family"].strip(), "model", info["model"].strip(),
          "stepping", info["stepping"].strip(), "| microcode", info["microcode"].strip())
    ac = [read(p) for p in glob.glob("/sys/class/power_supply/A*/online")]
    print("AC online:", ac)
    if "1" not in ac:
        print("Connect the power adapter (on the battery the firmware changes the frequency itself)")
        return
    flex = rdmsr(0x194)
    print("OC lock (0x194 bit 20):", flex >> 20 & 1)

    print("== A) mailbox per plane")
    readable = []
    for plane, name in PLANES.items():
        caps = mailbox(plane, 0x01)
        current = mailbox(plane, 0x10)
        line = "%-7s caps status %#x (%s) ratio %d bits 8/9/10 = %d/%d/%d | read status %#x offset %.1f mV" % (
            name, status(caps), CODES.get(status(caps), "?"), caps & 0xFF, caps >> 8 & 1, caps >> 9 & 1,
            caps >> 10 & 1, status(current), mv(units(current)))
        if status(current) == 0:
            original_offsets[plane] = units(current)
            readable.append(plane)
        print(line)

    # P-core used for the voltage (the first CPU of cpu_core on a hybrid CPU)
    pcores = read("/sys/devices/cpu_core/cpus") if os.path.exists("/sys/devices/cpu_core/cpus") else "0"
    pcores = cpu_list(pcores)
    cpu = min(pcores)
    idle_v = (rdmsr(PERF_STATUS, cpu) >> 32 & 0xFFFF) / 8192
    print("core voltage of CPU %d at idle (MSR 0x198): %.4f V" % (cpu, idle_v))

    print("== A) write test per plane: %d mV, read back, back to 0" % TEST_MV)
    accepted = {}
    for plane in readable:
        w, r, u = set_offset(plane, to_units(TEST_MV))
        ok = w == 0 and r == 0 and u == to_units(TEST_MV)
        accepted[plane] = ok
        print("%-7s write status %#x (%s), read back %.1f mV -> %s" % (
            PLANES[plane], w, CODES.get(w, "?"), mv(u), "accepted" if ok else "NOT accepted"))
        set_offset(plane, 0)

    print("== B) effect: all CPUs at a fixed frequency under load, all offsets 0 except the tested")
    cpus = sorted(int(os.path.basename(p)[3:]) for p in glob.glob("/sys/devices/system/cpu/cpu[0-9]*")
                  if os.path.exists(p + "/cpufreq/scaling_max_freq"))
    for c in cpus:
        base = "/sys/devices/system/cpu/cpu%d/cpufreq/" % c
        original_freqs[base + "scaling_min_freq"] = read(base + "scaling_min_freq")
        original_freqs[base + "scaling_max_freq"] = read(base + "scaling_max_freq")
    for c in cpus:
        base = "/sys/devices/system/cpu/cpu%d/cpufreq/" % c
        low, high = int(read(base + "cpuinfo_min_freq")), int(read(base + "cpuinfo_max_freq"))
        target = max(low, min(high, 3000000 if c in pcores else 2500000))
        write(base + "scaling_max_freq", high)
        write(base + "scaling_min_freq", target)
        write(base + "scaling_max_freq", target)

    for _ in cpus:
        pid = os.fork()
        if pid == 0:
            busy()
        workers.append(pid)

    for plane in readable:
        set_offset(plane, 0)

    tests = [("core", {0: TEST_MV}), ("cache", {2: TEST_MV}), ("core+cache", {0: TEST_MV, 2: TEST_MV}),
             ("gpu", {1: TEST_MV}), ("plane3", {3: TEST_MV}), ("plane4", {4: TEST_MV})]
    tests = [(name, offsets) for name, offsets in tests if all(p in readable for p in offsets)]

    previous = measure(cpu)
    print("%-11s V %.4f  P %6.2f W  f %4.0f MHz" % ("offsets 0", *previous))
    results = []
    for name, offsets in tests:
        for plane, millivolts in offsets.items():
            set_offset(plane, to_units(millivolts))
        tested = measure(cpu)
        for plane in offsets:
            set_offset(plane, 0)
        following = measure(cpu)
        dv = (tested[0] - (previous[0] + following[0]) / 2) * 1000
        dp = tested[1] - (previous[1] + following[1]) / 2
        noise = abs(previous[1] - following[1])
        results.append((name, dv, dp, noise))
        print("%-11s V %.4f  P %6.2f W  f %4.0f MHz | dV %+6.1f mV  dP %+5.2f W (drift of P %.2f W)" % (
            name, *tested, dv, dp, noise))
        print("%-11s V %.4f  P %6.2f W  f %4.0f MHz" % ("offsets 0", *following))
        previous = following

    print("== summary (offset %d mV)" % TEST_MV)
    for name, dv, dp, noise in results:
        voltage = "voltage %+.1f mV" % dv
        power = "power %+.2f W" % dp
        works = dv <= TEST_MV * 0.6 or dp < -max(3 * noise, 0.5)
        print("%-11s %s, %s -> %s" % (name, voltage, power, "EFFECT" if works else "no clear effect"))


try:
    main()
except KeyboardInterrupt:
    print("interrupted")
finally:
    restore()
