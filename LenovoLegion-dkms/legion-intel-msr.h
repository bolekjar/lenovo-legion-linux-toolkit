/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#ifndef LEGION_INTEL_MSR_H_
#define LEGION_INTEL_MSR_H_

#include <linux/mutex.h>
#include <linux/notifier.h>
#include <linux/types.h>

struct device;
struct kset;

/*
 * Voltage planes of the OC mailbox (MSR 0x150)
 */
enum legion_intel_msr_plane {
	LEGION_INTEL_MSR_CPU = 0,
	LEGION_INTEL_MSR_GPU = 1,
	LEGION_INTEL_MSR_CACHE = 2,
	LEGION_INTEL_MSR_UNCORE = 3,
	LEGION_INTEL_MSR_ANALOGIO = 4,
	LEGION_INTEL_MSR_PLANES
};

/*
 * State of a plane, set when the module is loaded (legion_intel_msr_init()), 0 not offered:
 * @LEGION_INTEL_MSR_NOT_SUPPORTED: the CPU does not have the plane or ignores its offset.
 * @LEGION_INTEL_MSR_AVAILABLE: verified on this CPU model, the CPU allows the offset (capabilities).
 * @LEGION_INTEL_MSR_UNVERIFIED: not verified on this CPU model, offered by the module parameter allow_unverified.
 * @LEGION_INTEL_MSR_LOCKED: the BIOS does not allow the offset (the OC lock, the capabilities of the CPU, or a write
 *                           the CPU ignored).
 * @LEGION_INTEL_MSR_NOT_VERIFIED: not verified on this CPU model, not offered.
 */
enum legion_intel_msr_status {
	LEGION_INTEL_MSR_NOT_SUPPORTED,
	LEGION_INTEL_MSR_AVAILABLE,
	LEGION_INTEL_MSR_UNVERIFIED,
	LEGION_INTEL_MSR_LOCKED,
	LEGION_INTEL_MSR_NOT_VERIFIED,
};

/*
 * Limits of the voltage offsets in uV: conservative -150 mV for all Intel generations (12th gen to Core Ultra), the
 * BIOS allows up to +-300 mV; an overvolt (up to +150 mV) only with the module parameter allow_overvolt
 */
#define LEGION_INTEL_MSR_MAX_UNDERVOLT_UV 150000
#define LEGION_INTEL_MSR_MAX_OVERVOLT_UV 150000

/*
 * Step of the offset: 1/1024 V (977 uV)
 */
#define LEGION_INTEL_MSR_STEP_UV 977

/**
 * struct legion_intel_msr_plane_limits - Limits of a voltage plane
 * @min_uv: Minimal offset in uV (maximal undervolt, negative).
 * @max_uv: Maximal offset in uV (maximal overvolt).
 * @supported: The offset of the plane can be written (available or unverified).
 */
struct legion_intel_msr_plane_limits {
	int min_uv;
	int max_uv;
	bool supported;
};

/**
 * struct legion_intel_msr_private - State of the OC mailbox
 * @plane_limits: Limits of the planes.
 * @written: The offset of the plane was written by the driver (restored after a resume).
 * @written_units: The written offset (1/1024 V units, 11 bits as in the mailbox).
 * @locked: A write of the plane was ignored by the CPU (BIOS undervolt protection), kept until the reboot.
 * @oc_lock: The OC lock of the CPU (MSR_FLEX_RATIO bit 20) is set: no offset can be changed.
 * @status: State of the plane when the module was loaded.
 * @capabilities: Answer of the capabilities command of the plane (0 when not known).
 * @lock: Serializes the commands of the mailbox (one command at a time).
 */
struct legion_intel_msr_private {
	struct legion_intel_msr_plane_limits plane_limits[LEGION_INTEL_MSR_PLANES];
	bool written[LEGION_INTEL_MSR_PLANES];
	u32 written_units[LEGION_INTEL_MSR_PLANES];
	bool locked[LEGION_INTEL_MSR_PLANES];
	bool oc_lock;
	enum legion_intel_msr_status status[LEGION_INTEL_MSR_PLANES];
	u64 capabilities[LEGION_INTEL_MSR_PLANES];
	struct mutex lock;
};

/**
 * struct legion_intel_msr_data - Data of the module (one device, independent of the notebook)
 * @msr: State of the OC mailbox.
 * @fw_attr_dev: Device /sys/class/legion-intel-msr/legion-intel-msr-<id>.
 * @fw_attr_kset: Directory attributes of the device.
 * @ida_id: Number of the device.
 * @pm_notifier: Restores the offsets after a resume.
 */
struct legion_intel_msr_data {
	struct legion_intel_msr_private msr;
	struct device *fw_attr_dev;
	struct kset *fw_attr_kset;
	int ida_id;
	struct notifier_block pm_notifier;
};

int legion_intel_msr_write_offset(struct legion_intel_msr_private *priv,
				  enum legion_intel_msr_plane plane,
				  int offset_uv);
int legion_intel_msr_read_offset(struct legion_intel_msr_private *priv,
				 enum legion_intel_msr_plane plane,
				 int *offset_uv);
int legion_intel_msr_restore_offset(struct legion_intel_msr_private *priv,
				    enum legion_intel_msr_plane plane,
				    int *offset_uv);

bool legion_intel_msr_locked(struct legion_intel_msr_private *priv,
			     enum legion_intel_msr_plane plane);
const char *legion_intel_msr_status(struct legion_intel_msr_private *priv,
				    enum legion_intel_msr_plane plane);

int legion_intel_msr_init(struct legion_intel_msr_private *priv);
void legion_intel_msr_exit(struct legion_intel_msr_private *priv);

#endif /* LEGION_INTEL_MSR_H_ */
