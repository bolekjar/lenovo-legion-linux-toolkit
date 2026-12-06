#!/usr/bin/env python3
# Second round for the cache (ring) plane of the OC mailbox: its voltage can not be read, only the package power.
#  - all CPUs and the ring at fixed frequencies, a load which goes over the ring (every thread streams over 4 MB, more
#    than its L2: the misses go over the ring to the L3 and the memory)
#  - 6 cycles of the cache offset -40 mV between offsets 0, and 6 sham cycles (offset stays 0): the sham cycles
#    show the noise; the cache works when every real cycle lowers the power more than every sham cycle (the groups do
#    not overlap: p = 1/462 by chance, Mann-Whitney one-sided) and by at least 0.3 W on average
# The core offset stays 0 during the test. Run on AC, the GUI closed:
#   sudo python3 msr-undervolt-cache.py 2>&1 | tee msr-undervolt-cache.txt
# Takes about 5 minutes. At the end (also on Ctrl+C or an error) the original offsets and frequencies are set again.
import glob
import os
import signal
import statistics
import struct
import subprocess
import sys
import tempfile
import time

MAILBOX = 0x150
CACHE = 2
CORE = 0
TEST_MV = -40
CYCLES = 6
SETTLE_S = 2
MEASURE_S = 6
UNCORE = glob.glob("/sys/devices/system/cpu/intel_uncore_frequency/package_*_die_*")
RING_KHZ = 3000000

LOAD_C = r"""
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
int main(void)
{
    const size_t size = 4u << 20;
    volatile uint64_t *buffer = malloc(size);
    uint64_t sum = 0;
    memset((void *)buffer, 1, size);
    for (;;)
        for (size_t i = 0; i < size / 8; i += 8) {
            sum += buffer[i];
            buffer[i] = sum;
        }
}
"""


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


def mv(raw_units):
    signed = raw_units - 0x800 if raw_units & 0x400 else raw_units
    return signed * 1000 / 1024


def to_units(millivolts):
    return round(millivolts * 1.024) & 0x7FF


def set_offset(plane, raw_units):
    written = mailbox(plane, 0x11, raw_units << 21)
    back = mailbox(plane, 0x10)
    if written >> 32 & 0xFF or back >> 21 & 0x7FF != raw_units:
        raise RuntimeError("plane %d: offset %.1f mV not accepted (status %#x)" % (plane, mv(raw_units), written >> 32 & 0xFF))


def cpu_list(text):
    result = set()
    for part in text.split(","):
        if "-" in part:
            first, last = part.split("-")
            result.update(range(int(first), int(last) + 1))
        elif part:
            result.add(int(part))
    return result


original_offsets = {}
original_freqs = []
workers = []


def restore():
    for pid in workers:
        try:
            os.kill(pid, signal.SIGKILL)
            os.waitpid(pid, 0)
        except OSError:
            pass
    workers.clear()
    for plane, raw in original_offsets.items():
        try:
            set_offset(plane, raw)
        except Exception as error:
            print("RESTORE of the offset of plane %d failed: %s" % (plane, error))
    # twice: the order of min / max does not matter then
    for _ in range(2):
        for path, value in original_freqs:
            try:
                write(path, value)
            except OSError:
                pass
    print("== restored: offsets %s, %d frequency limits"
          % ({p: "%.1f mV" % mv(u) for p, u in original_offsets.items()}, len(original_freqs)))


def power():
    path = "/sys/class/powercap/intel-rapl:0/energy_uj"
    time.sleep(SETTLE_S)
    e0, t0 = int(read(path)), time.monotonic()
    time.sleep(MEASURE_S)
    e1, t1 = int(read(path)), time.monotonic()
    return (e1 - e0) / 1e6 / (t1 - t0)


def main():
    os.system("modprobe msr")
    print("==", read("/sys/class/dmi/id/product_version"), "| BIOS", read("/sys/class/dmi/id/bios_version"))
    if "1" not in [read(p) for p in glob.glob("/sys/class/power_supply/A*/online")]:
        print("Connect the power adapter")
        return

    for plane in (CORE, CACHE):
        value = mailbox(plane, 0x10)
        if value >> 32 & 0xFF:
            print("plane %d can not be read (status %#x)" % (plane, value >> 32 & 0xFF))
            return
        original_offsets[plane] = value >> 21 & 0x7FF
    print("original offsets: core %.1f mV, cache %.1f mV" % (mv(original_offsets[CORE]), mv(original_offsets[CACHE])))

    # load program
    directory = tempfile.mkdtemp()
    source, binary = os.path.join(directory, "load.c"), os.path.join(directory, "load")
    with open(source, "w") as f:
        f.write(LOAD_C)
    subprocess.run(["gcc", "-O2", "-o", binary, source], check=True)

    # fixed frequencies: P-cores 3 GHz, E-cores 2.5 GHz, ring 3 GHz
    pcores = cpu_list(read("/sys/devices/cpu_core/cpus")) if os.path.exists("/sys/devices/cpu_core/cpus") else set()
    cpus = sorted(int(os.path.basename(p)[3:]) for p in glob.glob("/sys/devices/system/cpu/cpu[0-9]*")
                  if os.path.exists(p + "/cpufreq/scaling_max_freq"))
    for c in cpus:
        base = "/sys/devices/system/cpu/cpu%d/cpufreq/" % c
        original_freqs.extend([(base + "scaling_min_freq", read(base + "scaling_min_freq")),
                               (base + "scaling_max_freq", read(base + "scaling_max_freq"))])
    for directory in UNCORE:
        original_freqs.extend([(directory + "/min_freq_khz", read(directory + "/min_freq_khz")),
                               (directory + "/max_freq_khz", read(directory + "/max_freq_khz"))])
    for c in cpus:
        base = "/sys/devices/system/cpu/cpu%d/cpufreq/" % c
        low, high = int(read(base + "cpuinfo_min_freq")), int(read(base + "cpuinfo_max_freq"))
        target = max(low, min(high, 3000000 if c in pcores or not pcores else 2500000))
        write(base + "scaling_max_freq", high)
        write(base + "scaling_min_freq", target)
        write(base + "scaling_max_freq", target)
    for directory in UNCORE:
        low, high = int(read(directory + "/initial_min_freq_khz")), int(read(directory + "/initial_max_freq_khz"))
        target = max(low, min(high, RING_KHZ))
        write(directory + "/max_freq_khz", high)
        write(directory + "/min_freq_khz", target)
        write(directory + "/max_freq_khz", target)
        print("ring fixed at %d MHz" % (target // 1000))

    for c in cpus:
        pid = os.fork()
        if pid == 0:
            signal.signal(signal.SIGINT, signal.SIG_IGN)
            os.sched_setaffinity(0, {c})
            os.execv(binary, [binary])
        workers.append(pid)

    set_offset(CORE, 0)
    set_offset(CACHE, 0)
    time.sleep(5)

    # real and sham cycles alternate: real, sham, real, sham, ...
    real, sham = [], []
    before = power()
    print("start           P %6.2f W" % before)
    for cycle in range(CYCLES * 2):
        is_real = cycle % 2 == 0
        if is_real:
            set_offset(CACHE, to_units(TEST_MV))
        tested = power()
        set_offset(CACHE, 0)
        after = power()
        delta = tested - (before + after) / 2
        (real if is_real else sham).append(delta)
        print("%-5s cycle %2d  P %6.2f W between %6.2f / %6.2f W -> dP %+5.2f W"
              % ("cache" if is_real else "sham", cycle // 2 + 1, tested, before, after, delta))
        before = after

    print("== summary: cache %d mV, %d cycles" % (TEST_MV, CYCLES))
    print("cache dP: %s, mean %+.2f W" % (" ".join("%+.2f" % d for d in real), statistics.mean(real)))
    print("sham  dP: %s, mean %+.2f W, largest |dP| %.2f W"
          % (" ".join("%+.2f" % d for d in sham), statistics.mean(sham), max(abs(d) for d in sham)))
    works = max(real) < min(sham) and statistics.mean(real) - statistics.mean(sham) < -0.3
    print("-> %s" % ("EFFECT of the cache offset" if works else "no clear effect of the cache offset"))


try:
    main()
except KeyboardInterrupt:
    print("interrupted")
finally:
    restore()
