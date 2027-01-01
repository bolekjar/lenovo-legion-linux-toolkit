// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 *
 * Intel CPU voltage offsets (OC mailbox MSR 0x150), a module independent of the
 * notebook (loaded by the kernel on every Intel CPU, legion_intel_msr_autoload),
 * refused on a CPU without the OC mailbox. The attributes are in
 * legion-intel-msr-sysfs.c.
 *
 * The OC mailbox is not an architectural interface (its commands are specific to the CPU model): a plane is offered
 * only when it was verified on the CPU model (an offset measurably changes the voltage, legion_intel_msr_verified)
 * and the CPU allows the offset (capabilities of the plane, the OC lock), other planes only with the module parameter
 * allow_unverified.
 *
 * After a resume the offsets written by the driver are checked and written again
 * when the CPU / firmware reset them.
 */

#include "legion-intel-msr.h"
#include "legion-intel-msr-sysfs.h"

#include <asm/cpu_device_id.h>
#include <asm/intel-family.h>
#include <asm/msr.h>
#include <linux/bitops.h>
#include <linux/delay.h>
#include <linux/kernel.h>
#include <linux/device.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/suspend.h>
#include <linux/version.h>

/*
 * OC mailbox (MSR 0x150), common for the package: every command is done on CPU 0 from the process context (an IPI
 * per MSR access, no busy wait with the interrupts disabled), serialized by priv->lock.
 * [63] busy (set to start a command, cleared when done), [47:40] plane, [39:32] command,
 * [31:21] voltage offset (11-bit signed, 1/1024 V)
 */
#define MSR_OC_MAILBOX 0x150
#define MSR_OC_MAILBOX_BUSY BIT_ULL(63)
#define MSR_OC_MAILBOX_CMD_CAPABILITIES 0x01
#define MSR_OC_MAILBOX_CMD_READ_OFFSET 0x10
#define MSR_OC_MAILBOX_CMD_WRITE_OFFSET 0x11

/*
 * Capabilities of a plane (MAILBOX_OC_CMD_GET_OC_CAPABILITIES of the Intel reference code): [7:0] maximal OC ratio,
 * [8] ratio OC supported, [9] voltage overrides supported, [10] voltage offset supported. Measured on Alder Lake
 * (locked by the BIOS: bit 10 clear) and Arrow Lake (bit 10 set on the planes which work).
 */
#define MSR_OC_CAPS_VOLTAGE_OFFSET BIT_ULL(10)
#define MSR_OC_MAILBOX_POLLS 100 /* 10..20 us each */

#define MSR_OC_MAILBOX_CPU 0

/* MSR_FLEX_RATIO: the BIOS locks the overclocking (also the voltage offsets) by the OC lock bit */
#define MSR_FLEX_RATIO_REG 0x194
#define MSR_FLEX_RATIO_OC_LOCK BIT_ULL(20)

/*
 * Status of a finished command: bits [39:32], 0 success (the other codes depend on the CPU model, logged only)
 */
#define MSR_OC_MAILBOX_STATUS(value) ((u8)(((value) >> 32) & 0xFF))

static bool allow_overvolt;
module_param(allow_overvolt, bool, 0444);
MODULE_PARM_DESC(allow_overvolt,
		 "Allow positive voltage offsets (overvolt) up to +150 mV (default: undervolt only)");

static bool allow_unverified;
module_param(allow_unverified, bool, 0444);
MODULE_PARM_DESC(allow_unverified,
		 "Offer the voltage planes not verified on this CPU model, at your own risk (default: verified planes only)");

/*
 * Offset in uV to the format of the mailbox: 11-bit signed integer in 1/1024 V units (two's complement, truncated
 * toward zero), written to bits [31:21]
 */
static u32 uv_to_msr(int uv)
{
	const s32 offset_units = (uv * 1024) / 1000000;

	return (u32)offset_units & 0x7FF;
}

/*
 * Convert MSR format back to microvolts
 * MSR format: 11-bit signed integer in 1/1024 V units, bits [31:21] of the mailbox
 */
static int msr_to_uv(const u32 msr_value)
{
	const s32 offset_units = sign_extend32((msr_value >> 21) & 0x7FF, 10);

	/* 1/1024 V units to uV */
	return (offset_units * 1000000) / 1024;
}

/*
 * Offset within the limits of the plane
 */
static int validate_offset(const struct legion_intel_msr_private *priv,
			   enum legion_intel_msr_plane plane, int offset_uv)
{
	if (plane < 0 || plane >= LEGION_INTEL_MSR_PLANES)
		return -EINVAL;

	if (offset_uv < priv->plane_limits[plane].min_uv ||
	    offset_uv > priv->plane_limits[plane].max_uv)
		return -EINVAL;

	return 0;
}

static int mailbox_read(u64 *value)
{
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 16, 0)
	return rdmsrq_safe_on_cpu(MSR_OC_MAILBOX_CPU, MSR_OC_MAILBOX, value);
#else
	return rdmsrl_safe_on_cpu(MSR_OC_MAILBOX_CPU, MSR_OC_MAILBOX, value);
#endif
}

static int mailbox_write(const u64 value)
{
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 16, 0)
	return wrmsrq_safe_on_cpu(MSR_OC_MAILBOX_CPU, MSR_OC_MAILBOX, value);
#else
	return wrmsrl_safe_on_cpu(MSR_OC_MAILBOX_CPU, MSR_OC_MAILBOX, value);
#endif
}

/*
 * Wait until the mailbox clears the busy bit, the last read value is returned in value
 */
static int mailbox_wait_ready(u64 *value)
{
	for (int poll = 0; poll < MSR_OC_MAILBOX_POLLS; poll++) {
		const int err = mailbox_read(value);

		if (err)
			return err;

		if (!(*value & MSR_OC_MAILBOX_BUSY))
			return 0;

		usleep_range(10, 20);
	}

	return -ETIMEDOUT;
}

/*
 * Status of the finished commands (bits [39:32]): logged when it changes, to find out the codes of the CPUs
 * (e.g. the OC lock) before they are used for errors; the callers hold the lock
 */
static void log_status(const int plane, const u8 command, const u64 value)
{
	static int last_status[2] = { -1, -1 };
	const int index = command == MSR_OC_MAILBOX_CMD_WRITE_OFFSET;
	const u8 status = MSR_OC_MAILBOX_STATUS(value);

	if (last_status[index] == status)
		return;

	last_status[index] = status;

	pr_info("legion-intel-msr: status of the %s command (plane %d): %#x\n",
		index ? "write" : "read", plane, status);
}

/*
 * One command: the previous command must be finished (one command at a time), the result is valid when the
 * mailbox clears the busy bit
 */
static int mailbox_command(const int plane, const u8 command,
			   const u32 offset_encoded, u64 *value)
{
	const u64 msr_val = MSR_OC_MAILBOX_BUSY | ((u64)(plane & 0xFF) << 40) |
			    ((u64)command << 32) |
			    ((u64)(offset_encoded & 0x7FF) << 21);
	int err = mailbox_wait_ready(value);

	if (err)
		return err;

	err = mailbox_write(msr_val);
	if (err)
		return err;

	err = mailbox_wait_ready(value);
	if (err)
		return err;

	if (command != MSR_OC_MAILBOX_CMD_CAPABILITIES)
		log_status(plane, command, *value);

	return 0;
}

/*
 * Core Ultra CPUs (Meteor Lake, Arrow Lake) accept but silently ignore the writes of the uncore and analog I/O
 * offsets (the planes can be read), Raptor Lake supports the writes of all planes
 */
static const struct x86_cpu_id legion_intel_msr_no_uncore_write[] = {
	X86_MATCH_VFM(INTEL_METEORLAKE, NULL),
	X86_MATCH_VFM(INTEL_METEORLAKE_L, NULL),
	X86_MATCH_VFM(INTEL_ARROWLAKE_H, NULL),
	X86_MATCH_VFM(INTEL_ARROWLAKE, NULL),
	X86_MATCH_VFM(INTEL_ARROWLAKE_U, NULL),
	{}
};

/*
 * Planes verified on a CPU model (driver_data: bits of enum legion_intel_msr_plane): at fixed frequencies under a
 * constant load an offset of -40 mV measurably changes the voltage of the core (MSR_IA32_PERF_STATUS), the package
 * power or the GT power (RAPL): tools/msr-undervolt-verify.py, msr-undervolt-cache.py and msr-undervolt-planes.py of
 * the repository
 */
static const struct x86_cpu_id legion_intel_msr_verified[] = {
	/*
	 * Core Ultra 9 275HX (Legion Pro 7 16IAX10H): core -35 mV, cache -1.5 W, GPU -0.72 W of 7.5 W (the planes 3 and
	 * 5 do not exist, 4 refuses a write, 6 is locked)
	 */
	X86_MATCH_VFM(INTEL_ARROWLAKE,
		      (BIT(LEGION_INTEL_MSR_CPU) | BIT(LEGION_INTEL_MSR_GPU) |
		       BIT(LEGION_INTEL_MSR_CACHE))),
	/*
	 * Raptor Lake HX, i9-14900HX (Legion Pro 5 16IRX9, issue #9; Legion
	 * Pro 7 16IRX9H): core -38.6 mV and -5.5 W, cache -1.2 W (6 of 6
	 * cycles, the core and the ring share the rail: the higher request
	 * wins), GPU by the author on 16IRX9H (the iGPU was off in the report,
	 * GPU mode Dedicated); the planes 3 - 5 take a write without an effect,
	 * 6 is not supported. The same model for the other Raptor Lake HX and
	 * S CPUs (0xB7).
	 */
	X86_MATCH_VFM(INTEL_RAPTORLAKE,
		      (BIT(LEGION_INTEL_MSR_CPU) | BIT(LEGION_INTEL_MSR_GPU) |
		       BIT(LEGION_INTEL_MSR_CACHE))),
	{}
};

static const char *const legion_intel_msr_status_names[] = {
	[LEGION_INTEL_MSR_AVAILABLE] = "available",
	[LEGION_INTEL_MSR_UNVERIFIED] = "unverified",
	[LEGION_INTEL_MSR_LOCKED] = "locked",
	[LEGION_INTEL_MSR_NOT_VERIFIED] = "not_verified",
	[LEGION_INTEL_MSR_NOT_SUPPORTED] = "not_supported",
};

static const char *const legion_intel_msr_plane_names[] = {
	[LEGION_INTEL_MSR_CPU] = "core",
	[LEGION_INTEL_MSR_GPU] = "gpu",
	[LEGION_INTEL_MSR_CACHE] = "cache",
	[LEGION_INTEL_MSR_UNCORE] = "uncore",
	[LEGION_INTEL_MSR_ANALOGIO] = "analogio",
};

static void read_voltage_limits(struct legion_intel_msr_private *priv)
{
	for (int i = 0; i < LEGION_INTEL_MSR_PLANES; i++) {
		priv->plane_limits[i].min_uv = -LEGION_INTEL_MSR_MAX_UNDERVOLT_UV;
		priv->plane_limits[i].max_uv =
			allow_overvolt ? LEGION_INTEL_MSR_MAX_OVERVOLT_UV : 0;
		priv->plane_limits[i].supported = false;
	}
}

/*
 * State of a plane: the plane can be read, the CPU allows its offset (OC lock, capabilities: their meaning is known
 * on the verified CPU models, a clear offset bit is taken as locked on the others too: such a plane is not offered
 * anyway), the plane verified on the CPU model or allowed by allow_unverified
 */
static enum legion_intel_msr_status
probe_plane(struct legion_intel_msr_private *priv,
	    enum legion_intel_msr_plane plane, unsigned long verified,
	    bool no_uncore_write)
{
	u64 value = 0;
	bool caps_known;

	lockdep_assert_held(&priv->lock);

	if (mailbox_command(plane, MSR_OC_MAILBOX_CMD_READ_OFFSET, 0, &value) ||
	    MSR_OC_MAILBOX_STATUS(value))
		return LEGION_INTEL_MSR_NOT_SUPPORTED;

	if (no_uncore_write && (plane == LEGION_INTEL_MSR_UNCORE ||
				plane == LEGION_INTEL_MSR_ANALOGIO))
		return LEGION_INTEL_MSR_NOT_SUPPORTED;

	caps_known = !mailbox_command(plane, MSR_OC_MAILBOX_CMD_CAPABILITIES, 0,
				      &value) &&
		     !MSR_OC_MAILBOX_STATUS(value);
	if (caps_known)
		priv->capabilities[plane] = value;

	if (priv->oc_lock ||
	    (caps_known && !(value & MSR_OC_CAPS_VOLTAGE_OFFSET)))
		return LEGION_INTEL_MSR_LOCKED;

	if (caps_known && (verified & BIT(plane)))
		return LEGION_INTEL_MSR_AVAILABLE;

	return allow_unverified ? LEGION_INTEL_MSR_UNVERIFIED :
				  LEGION_INTEL_MSR_NOT_VERIFIED;
}

static void probe_planes(struct legion_intel_msr_private *priv)
{
	const struct x86_cpu_id *match = x86_match_cpu(legion_intel_msr_verified);
	const unsigned long verified = match ? match->driver_data : 0;
	const bool no_uncore_write =
		x86_match_cpu(legion_intel_msr_no_uncore_write);
	enum legion_intel_msr_status status;

	guard(mutex)(&priv->lock);

	for (int plane = 0; plane < LEGION_INTEL_MSR_PLANES; plane++) {
		status = probe_plane(priv, plane, verified, no_uncore_write);

		priv->status[plane] = status;
		priv->plane_limits[plane].supported =
			status == LEGION_INTEL_MSR_AVAILABLE ||
			status == LEGION_INTEL_MSR_UNVERIFIED;

		pr_info("legion-intel-msr: %s plane: %s (capabilities %#llx)\n",
			legion_intel_msr_plane_names[plane],
			legion_intel_msr_status_names[status],
			priv->capabilities[plane]);
	}
}

/*
 * The OC mailbox (MSR 0x150) is available on Intel CPUs only, it does not exist when its read faults
 */
static int check_msr_availability(void)
{
	u64 value = 0;

	if (boot_cpu_data.x86_vendor != X86_VENDOR_INTEL ||
	    boot_cpu_data.x86 < 6)
		return -ENODEV;

	if (mailbox_read(&value))
		return -ENODEV;

	return 0;
}

/**
 * legion_intel_msr_read_offset() - Read the voltage offset of a plane
 * @priv: State of the mailbox.
 * @plane: The plane.
 * @offset_uv: The offset in uV.
 *
 * Context: Takes priv->lock.
 * Return: 0 or an error of the mailbox.
 */
int legion_intel_msr_read_offset(struct legion_intel_msr_private *priv,
				 enum legion_intel_msr_plane plane,
				 int *offset_uv)
{
	u64 value = 0;
	int err;

	if (plane < 0 || plane >= LEGION_INTEL_MSR_PLANES)
		return -EINVAL;

	guard(mutex)(&priv->lock);

	err = mailbox_command(plane, MSR_OC_MAILBOX_CMD_READ_OFFSET, 0, &value);
	if (err)
		return err;

	*offset_uv = msr_to_uv((u32)value);

	return 0;
}

/**
 * legion_intel_msr_write_offset() - Write the voltage offset of a plane and verify it
 * @priv: State of the mailbox.
 * @plane: The plane.
 * @offset_uv: The offset in uV.
 *
 * The offset of the plane is common for the whole package (the same as intel-undervolt): one command on CPU 0.
 * The mailbox accepts the command also when the offset is locked (BIOS undervolt protection, OC lock) and
 * ignores it silently: the offset is read back, a different value is an error.
 *
 * Context: Takes priv->lock.
 * Return: 0, -EINVAL out of the limits, -EOPNOTSUPP for a plane which can not be written, -EIO for an offset
 * ignored by the CPU or an error of the mailbox.
 */
int legion_intel_msr_write_offset(struct legion_intel_msr_private *priv,
				  enum legion_intel_msr_plane plane,
				  int offset_uv)
{
	const u32 offset_encoded = uv_to_msr(offset_uv);
	u64 value = 0;
	u32 read_back;
	int err;

	guard(mutex)(&priv->lock);

	/* Validate plane first, it is used as index below */
	err = validate_offset(priv, plane, offset_uv);
	if (err)
		return err;

	if (!priv->plane_limits[plane].supported)
		return -EOPNOTSUPP;

	err = mailbox_command(plane, MSR_OC_MAILBOX_CMD_WRITE_OFFSET,
			      offset_encoded, &value);
	if (err)
		return err;

	err = mailbox_command(plane, MSR_OC_MAILBOX_CMD_READ_OFFSET, 0, &value);
	if (err)
		return err;

	read_back = (u32)(value >> 21) & 0x7FF;
	if (read_back != (offset_encoded & 0x7FF)) {
		pr_warn_ratelimited(
			"legion-intel-msr: offset %d uV of plane %d was not applied (read back %d uV), undervolting is probably locked in the BIOS\n",
			offset_uv, plane, msr_to_uv(read_back << 21));
		priv->locked[plane] = true;
		return -EIO;
	}

	priv->written[plane] = true;
	priv->written_units[plane] = offset_encoded & 0x7FF;

	return 0;
}

/**
 * legion_intel_msr_restore_offset() - Write the offset of a plane again when it was lost
 * @priv: State of the mailbox.
 * @plane: The plane.
 * @offset_uv: The restored offset in uV.
 *
 * After a resume: some CPUs / firmware reset the offsets of the OC mailbox (others keep them). Only a plane written
 * by the driver is checked, its offset is written again only when it differs, and verified.
 *
 * Context: Takes priv->lock.
 * Return: 1 restored, 0 nothing to do, -EIO not applied or an error of the mailbox.
 */
int legion_intel_msr_restore_offset(struct legion_intel_msr_private *priv,
				    enum legion_intel_msr_plane plane,
				    int *offset_uv)
{
	u64 value = 0;
	u32 units;
	int err;

	if (plane < 0 || plane >= LEGION_INTEL_MSR_PLANES)
		return -EINVAL;

	guard(mutex)(&priv->lock);

	if (!priv->written[plane] || !priv->plane_limits[plane].supported)
		return 0;

	units = priv->written_units[plane];

	err = mailbox_command(plane, MSR_OC_MAILBOX_CMD_READ_OFFSET, 0, &value);
	if (err)
		return err;

	pr_debug("legion-intel-msr: resume: plane %d written %#x, mailbox %#llx\n",
		 plane, units, value);

	if (((u32)(value >> 21) & 0x7FF) == units)
		return 0;

	err = mailbox_command(plane, MSR_OC_MAILBOX_CMD_WRITE_OFFSET, units,
			      &value);
	if (err)
		return err;

	err = mailbox_command(plane, MSR_OC_MAILBOX_CMD_READ_OFFSET, 0, &value);
	if (err)
		return err;

	if (((u32)(value >> 21) & 0x7FF) != units) {
		priv->locked[plane] = true;
		return -EIO;
	}

	*offset_uv = msr_to_uv(units << 21);

	return 1;
}

/**
 * legion_intel_msr_locked() - The offset of a plane can not be changed
 * @priv: State of the mailbox.
 * @plane: The plane.
 *
 * Known by the OC lock of the CPU (set by the BIOS, read at the init) or learned from a write which the CPU ignored
 * (BIOS undervolt protection does not set the OC lock, the mailbox accepts the command and keeps the old offset):
 * true until the reboot. Without either the plane is not known to be locked.
 *
 * Context: Takes priv->lock.
 * Return: true when locked.
 */
bool legion_intel_msr_locked(struct legion_intel_msr_private *priv,
			     enum legion_intel_msr_plane plane)
{
	if (plane < 0 || plane >= LEGION_INTEL_MSR_PLANES)
		return false;

	guard(mutex)(&priv->lock);

	return priv->oc_lock || priv->locked[plane] ||
	       priv->status[plane] == LEGION_INTEL_MSR_LOCKED;
}

/**
 * legion_intel_msr_status() - State of a plane
 * @priv: State of the mailbox.
 * @plane: The plane.
 *
 * Context: Takes priv->lock.
 * Return: "available", "unverified", "locked" (also after a write the CPU ignored), "not_verified" or "not_supported".
 */
const char *legion_intel_msr_status(struct legion_intel_msr_private *priv,
				    enum legion_intel_msr_plane plane)
{
	if (plane < 0 || plane >= LEGION_INTEL_MSR_PLANES)
		return legion_intel_msr_status_names[LEGION_INTEL_MSR_NOT_SUPPORTED];

	guard(mutex)(&priv->lock);

	if (priv->locked[plane])
		return legion_intel_msr_status_names[LEGION_INTEL_MSR_LOCKED];

	return legion_intel_msr_status_names[priv->status[plane]];
}

/*
 * OC lock of the CPU (MSR_FLEX_RATIO bit 20): only read, a CPU without the register is not locked
 */
static bool read_oc_lock(void)
{
	u64 value = 0;

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 16, 0)
	if (rdmsrq_safe_on_cpu(MSR_OC_MAILBOX_CPU, MSR_FLEX_RATIO_REG, &value))
#else
	if (rdmsrl_safe_on_cpu(MSR_OC_MAILBOX_CPU, MSR_FLEX_RATIO_REG, &value))
#endif
		return false;

	return value & MSR_FLEX_RATIO_OC_LOCK;
}

/**
 * legion_intel_msr_init() - Check the OC mailbox, the limits and the state of the planes
 * @priv: State of the mailbox.
 *
 * Return: 0 or -ENODEV without the OC mailbox.
 */
int legion_intel_msr_init(struct legion_intel_msr_private *priv)
{
	int err;

	mutex_init(&priv->lock);

	read_voltage_limits(priv);

	err = check_msr_availability();
	if (err) {
		mutex_destroy(&priv->lock);
		return err;
	}

	priv->oc_lock = read_oc_lock();
	if (priv->oc_lock)
		pr_info("legion-intel-msr: the OC lock of the CPU is set by the BIOS, the voltage offsets can not be changed\n");

	probe_planes(priv);

	return 0;
}

void legion_intel_msr_exit(struct legion_intel_msr_private *priv)
{
	mutex_destroy(&priv->lock);
}

/*
 * After a resume (suspend to RAM, hibernation): the offsets written by the driver
 * are written again when they were reset, user space gets the uevent of a
 * restored offset
 */
static int legion_intel_msr_pm_notify(struct notifier_block *nb,
				      unsigned long action, void *data)
{
	struct legion_intel_msr_data *msr_data =
		container_of(nb, struct legion_intel_msr_data, pm_notifier);
	int offset_uv = 0;
	int ret;

	if (action != PM_POST_SUSPEND && action != PM_POST_HIBERNATION &&
	    action != PM_POST_RESTORE)
		return NOTIFY_DONE;

	dev_dbg(msr_data->fw_attr_dev, "checking the offsets after the resume\n");

	for (int plane = 0; plane < LEGION_INTEL_MSR_PLANES; plane++) {
		ret = legion_intel_msr_restore_offset(&msr_data->msr, plane,
						      &offset_uv);
		if (ret < 0) {
			dev_warn(msr_data->fw_attr_dev,
				 "offset of plane %d was reset by the resume and can not be restored: %d\n",
				 plane, ret);
		} else if (ret > 0) {
			dev_info(msr_data->fw_attr_dev,
				 "offset %d uV of plane %d restored after the resume\n",
				 offset_uv, plane);
			legion_intel_msr_sysfs_offset_restored(msr_data, plane,
							       offset_uv);
		}
	}

	return NOTIFY_OK;
}

/*
 * Data of the module: one instance (a module without a device), found by
 * legion_intel_msr_module_exit()
 */
static struct legion_intel_msr_data *legion_intel_msr_data;

/*
 * Alias of the module: the kernel (udev) loads it on every Intel CPU, not on AMD; a CPU without the OC mailbox
 * refuses it in legion_intel_msr_module_init()
 */
static const struct x86_cpu_id legion_intel_msr_autoload[] = {
	X86_MATCH_VENDOR_FEATURE(INTEL, X86_FEATURE_MSR, NULL),
	{}
};
MODULE_DEVICE_TABLE(x86cpu, legion_intel_msr_autoload);

static int __init legion_intel_msr_module_init(void)
{
	struct legion_intel_msr_data *data;
	int err;

	data = kzalloc(sizeof(*data), GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	err = legion_intel_msr_init(&data->msr);
	if (err) {
		pr_info("legion-intel-msr: Intel OC mailbox (MSR 0x150) not available: %d\n",
			err);
		goto err_free;
	}

	err = legion_intel_msr_sysfs_init(data);
	if (err)
		goto err_msr_exit;

	data->pm_notifier.notifier_call = legion_intel_msr_pm_notify;
	err = register_pm_notifier(&data->pm_notifier);
	if (err)
		goto err_sysfs_exit;

	legion_intel_msr_data = data;

	return 0;

err_sysfs_exit:
	legion_intel_msr_sysfs_exit(data);
err_msr_exit:
	legion_intel_msr_exit(&data->msr);
err_free:
	kfree(data);
	return err;
}

static void __exit legion_intel_msr_module_exit(void)
{
	struct legion_intel_msr_data *data = legion_intel_msr_data;

	unregister_pm_notifier(&data->pm_notifier);
	legion_intel_msr_sysfs_exit(data);
	legion_intel_msr_exit(&data->msr);
	kfree(data);
}

module_init(legion_intel_msr_module_init);
module_exit(legion_intel_msr_module_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Jaroslav Bolek");
MODULE_DESCRIPTION(
	"Intel CPU voltage offsets (OC mailbox MSR 0x150), part of Lenovo Legion Linux Toolkit");
MODULE_VERSION(LEGION_VERSION);
