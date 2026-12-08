#!/usr/bin/env python3
# The other voltage planes of the OC mailbox (MSR 0x150): the GPU plane and the planes 3 - 6 (the domains of the Intel
# reference code: 3 reserved, 4 system agent, 5 L2 Atom, 6 memory controller).
#  A) mailbox: capabilities (0x01), read (0x10), a write test (0x11) and back, for the planes 0 - 6
#  B) the GPU plane: the iGPU at its maximum under a Vulkan load (ffmpeg, no window), the GT power (RAPL
#     "uncore" domain) with -40 mV, 6 cycles between offsets 0 and 6 sham cycles (offset stays 0)
#  C) the planes 3 - 6 which take a write: all CPUs and the ring at fixed frequencies under a load over the memory,
#     the package power with -20 mV (less: the system agent and the memory controller), the same cycles
# A plane works when every real cycle lowers the power more than every sham cycle (p = 1/462 by chance) and by at least
# 0.3 W on average (the GT: 0.1 W).
# Run on AC, the GUI closed, the iGPU must be enabled (hybrid mode); needs ffmpeg with Vulkan:
#   sudo python3 msr-undervolt-planes.py 2>&1 | tee msr-undervolt-planes.txt
# Takes about 10 minutes. At the end (also on Ctrl+C or an error) the original offsets and frequencies are set again.
import glob
import os
import signal
import statistics
import struct
import subprocess
import tempfile
import time

MAILBOX = 0x150
PLANES = {0: "core", 1: "gpu", 2: "cache", 3: "plane3", 4: "plane4 (system agent)", 5: "plane5 (L2 Atom)",
          6: "plane6 (memory controller)"}
CODES = {0: "success", 1: "OC locked", 2: "invalid domain", 3: "max ratio exceeded", 4: "max voltage exceeded",
         5: "OC not supported", 6: "write failed", 7: "read failed"}
GPU_MV = -40
OTHER_MV = -20
CYCLES = 6
SETTLE_S = 2
MEASURE_S = 6
GT_CARD = None            # i915 card of the iGPU: its frequency is printed with every measurement of the GT
CPU_KHZ_P, CPU_KHZ_E, RING_KHZ = 3000000, 2500000, 3000000
RAPL_PACKAGE = "/sys/class/powercap/intel-rapl:0/energy_uj"

LOAD_C = r"""
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
int main(void)
{
    const size_t size = 64u << 20;     /* more than the L3: the memory controller works */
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


def status(value):
    return value >> 32 & 0xFF


def mv(units):
    return (units - 0x800 if units & 0x400 else units) * 1000 / 1024


def to_units(millivolts):
    return round(millivolts * 1.024) & 0x7FF


def set_offset(plane, units):
    written = mailbox(plane, 0x11, units << 21)
    back = mailbox(plane, 0x10)
    return status(written), status(back), back >> 21 & 0x7FF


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
original_values = []      # (path, value) of the frequencies
workers = []


def stop_workers():
    for pid in workers:
        try:
            os.kill(pid, signal.SIGKILL)
            os.waitpid(pid, 0)
        except OSError:
            pass
    workers.clear()


def restore():
    stop_workers()
    for plane, units in original_offsets.items():
        try:
            set_offset(plane, units)
        except Exception as error:
            print("RESTORE of the offset of plane %d failed: %s" % (plane, error))
    for _ in range(2):
        for path, value in original_values:
            try:
                write(path, value)
            except OSError:
                pass
    print("== restored: offsets %s, %d frequency limits"
          % ({PLANES[p]: "%.1f mV" % mv(u) for p, u in original_offsets.items()}, len(original_values)))


def keep(path):
    original_values.append((path, read(path)))


def power(path):
    time.sleep(SETTLE_S)
    e0, t0 = int(read(path)), time.monotonic()
    time.sleep(MEASURE_S)
    e1, t1 = int(read(path)), time.monotonic()
    return (e1 - e0) / 1e6 / (t1 - t0)


def cycles(plane, millivolts, path, label, minimum):
    """Real and sham cycles of a plane, the verdict"""
    real, sham = [], []
    before = power(path)
    for cycle in range(CYCLES * 2):
        is_real = cycle % 2 == 0
        if is_real:
            set_offset(plane, to_units(millivolts))
        tested = power(path)
        set_offset(plane, 0)
        after = power(path)
        delta = tested - (before + after) / 2
        (real if is_real else sham).append(delta)
        frequency = " GT %s MHz" % read(GT_CARD + "/gt_act_freq_mhz") if GT_CARD and plane == 1 else ""
        print("  %-5s %2d  P %6.2f W between %6.2f / %6.2f W -> dP %+5.2f W%s"
              % ("real" if is_real else "sham", cycle // 2 + 1, tested, before, after, delta, frequency))
        before = after
    works = max(real) < min(sham) and statistics.mean(real) - statistics.mean(sham) < -minimum
    print("  %s %d mV (%s): real %s | sham %s -> %s" % (
        PLANES[plane], millivolts, label, " ".join("%+.2f" % d for d in real), " ".join("%+.2f" % d for d in sham),
        "EFFECT" if works else "no clear effect"))
    return works


def gpu_test():
    cards = [c for c in glob.glob("/sys/class/drm/card[0-9]")
             if os.path.exists(c + "/gt_max_freq_mhz") and os.path.realpath(c + "/device/driver").endswith("i915")]
    gt_rapl = [p for p in glob.glob("/sys/class/powercap/intel-rapl:0:*") if read(p + "/name") == "uncore"]
    if not cards or not gt_rapl:
        print("no i915 iGPU or no RAPL domain uncore: the GPU plane is not measured")
        return None
    card = cards[0]
    # not fixed: the firmware (SLPC) refuses the limits, under the load the GT runs at its maximum anyway (checked at
    # every measurement)
    global GT_CARD
    GT_CARD = card

    # the Vulkan device of the Intel iGPU by its name (vulkaninfo lists nothing under sudo)
    command = ["ffmpeg", "-hide_banner", "-loglevel", "error", "-init_hw_device", "vulkan=gpu:Intel",
               "-filter_hw_device", "gpu", "-f", "lavfi", "-i", "testsrc2=s=1920x1080:r=600",
               "-vf", "format=yuv420p,hwupload," + ",".join(["gblur_vulkan=sigma=40"] * 4), "-f", "null", "-"]
    process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    workers.append(process.pid)
    time.sleep(4)
    print("  iGPU %s at %s MHz, the GT power %.2f W under the load" % (card, read(card + "/gt_act_freq_mhz"),
                                                                     power(gt_rapl[0] + "/energy_uj")))
    works = cycles(1, GPU_MV, gt_rapl[0] + "/energy_uj", "the GT power", 0.1)
    stop_workers()
    return works


def memory_test(planes):
    directory = tempfile.mkdtemp()
    source, binary = os.path.join(directory, "load.c"), os.path.join(directory, "load")
    with open(source, "w") as f:
        f.write(LOAD_C)
    subprocess.run(["gcc", "-O2", "-o", binary, source], check=True)

    pcores = cpu_list(read("/sys/devices/cpu_core/cpus")) if os.path.exists("/sys/devices/cpu_core/cpus") else set()
    cpus = sorted(int(os.path.basename(p)[3:]) for p in glob.glob("/sys/devices/system/cpu/cpu[0-9]*")
                  if os.path.exists(p + "/cpufreq/scaling_max_freq"))
    for c in cpus:
        base = "/sys/devices/system/cpu/cpu%d/cpufreq/" % c
        keep(base + "scaling_min_freq")
        keep(base + "scaling_max_freq")
        low, high = int(read(base + "cpuinfo_min_freq")), int(read(base + "cpuinfo_max_freq"))
        target = max(low, min(high, CPU_KHZ_P if c in pcores or not pcores else CPU_KHZ_E))
        write(base + "scaling_max_freq", high)
        write(base + "scaling_min_freq", target)
        write(base + "scaling_max_freq", target)
    for uncore in glob.glob("/sys/devices/system/cpu/intel_uncore_frequency/package_*_die_*"):
        keep(uncore + "/min_freq_khz")
        keep(uncore + "/max_freq_khz")
        low, high = int(read(uncore + "/initial_min_freq_khz")), int(read(uncore + "/initial_max_freq_khz"))
        target = max(low, min(high, RING_KHZ))
        write(uncore + "/max_freq_khz", high)
        write(uncore + "/min_freq_khz", target)
        write(uncore + "/max_freq_khz", target)
    for c in cpus:
        pid = os.fork()
        if pid == 0:
            signal.signal(signal.SIGINT, signal.SIG_IGN)
            os.sched_setaffinity(0, {c})
            os.execv(binary, [binary])
        workers.append(pid)
    time.sleep(5)
    results = {plane: cycles(plane, OTHER_MV, RAPL_PACKAGE, "the package power", 0.3) for plane in planes}
    stop_workers()
    return results


def main():
    os.system("modprobe msr")
    print("==", read("/sys/class/dmi/id/product_version"), "| BIOS", read("/sys/class/dmi/id/bios_version"))
    if "1" not in [read(p) for p in glob.glob("/sys/class/power_supply/A*/online")]:
        print("Connect the power adapter")
        return

    print("== A) mailbox, planes 0 - 6 (test write %d mV for the GPU, %d mV for 3 - 6)" % (GPU_MV, OTHER_MV))
    accepted = []
    for plane, name in PLANES.items():
        caps = mailbox(plane, 0x01)
        current = mailbox(plane, 0x10)
        line = "%-27s caps %#x (%s) bits 8/9/10 = %d/%d/%d | read %#x (%s) %.1f mV" % (
            name, status(caps), CODES.get(status(caps), "?"), caps >> 8 & 1, caps >> 9 & 1, caps >> 10 & 1,
            status(current), CODES.get(status(current), "?"), mv(current >> 21 & 0x7FF))
        if status(current) == 0:
            original_offsets[plane] = current >> 21 & 0x7FF
            if plane in (1, 3, 4, 5, 6):
                test = to_units(GPU_MV if plane == 1 else OTHER_MV)
                w, r, units = set_offset(plane, test)
                set_offset(plane, original_offsets[plane])
                ok = w == 0 and r == 0 and units == test
                line += " | write %#x (%s), read back %.1f mV -> %s" % (
                    w, CODES.get(w, "?"), mv(units), "accepted" if ok else "NOT accepted")
                if ok:
                    accepted.append(plane)
        print(line)

    for plane in original_offsets:
        set_offset(plane, 0)

    print("== B) GPU plane")
    gpu = gpu_test() if 1 in accepted else None

    others = [plane for plane in accepted if plane >= 3]
    print("== C) planes 3 - 6 which take a write: %s" % ([PLANES[p] for p in others] or "none"))
    memory = memory_test(others) if others else {}

    print("== summary")
    print("gpu: %s" % ("EFFECT" if gpu else "no clear effect" if gpu is False else "not measured"))
    for plane, works in memory.items():
        print("%s: %s" % (PLANES[plane], "EFFECT" if works else "no clear effect"))


try:
    main()
except KeyboardInterrupt:
    print("interrupted")
finally:
    restore()
