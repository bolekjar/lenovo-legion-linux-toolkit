// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 *
 * The owner of the thermal mode (/dev/legion-power-mode) and its writers (see
 * legion-wmi-gamezone-owner.h). The data are in the driver data of the
 * Gamezone interface and an open file uses them: the device can not be unbound
 * by hand (suppress_bind_attrs) and the file keeps the module loaded (owner of
 * the file operations).
 */
#include "legion-wmi-gamezone-owner.h"

#include <linux/cleanup.h>
#include <linux/device.h>
#include <linux/fs.h>
#include <linux/kobject.h>
#include <linux/module.h>
#include <linux/string.h>
#include <linux/sysfs.h>
#include <linux/timekeeping.h>

static struct legion_wmi_gz_owner *legion_wmi_gz_owner_of(struct file *file)
{
	/* misc_open() sets private_data to the miscdevice */
	return container_of(file->private_data, struct legion_wmi_gz_owner, dev);
}

/*
 * The caller holds the lock. The name of the process (its main thread), not of
 * the thread which wrote (e.g. "Thread-24 (_thr" of tuned).
 */
static void legion_wmi_gz_owner_record(struct legion_wmi_gz_writer *writer,
				       const unsigned int mode)
{
	writer->tgid = task_tgid_nr(current);
	get_task_comm(writer->comm, current->group_leader);
	writer->time_ns = ktime_get_boottime_ns();
	writer->mode = mode;
}

/* The caller does not hold the lock: the log and the uevent of the parent */
static void legion_wmi_gz_owner_refused(struct legion_wmi_gz_owner *owner,
					const struct legion_wmi_gz_writer *writer,
					const pid_t tgid)
{
	char refused[16 + TASK_COMM_LEN];
	char refused_pid[32];
	char refused_mode[32];
	char *envp[] = { refused, refused_pid, refused_mode, NULL };

	dev_info_ratelimited(owner->parent,
			     "Thermal mode %u by %s (%d) refused: owned by the process %d\n",
			     writer->mode, writer->comm, writer->tgid, tgid);

	snprintf(refused, sizeof(refused), "LEGION_REFUSED=%s", writer->comm);
	snprintf(refused_pid, sizeof(refused_pid), "LEGION_REFUSED_PID=%d",
		 writer->tgid);
	snprintf(refused_mode, sizeof(refused_mode), "LEGION_REFUSED_MODE=%u",
		 writer->mode);
	kobject_uevent_env(&owner->parent->kobj, KOBJ_CHANGE, envp);
}

/**
 * legion_wmi_gz_owner_set() - Set the thermal mode when the current process
 *                             may set it.
 * @owner: The owner of the thermal mode.
 * @mode: The thermal mode to set.
 * @get: Gets the thermal mode the firmware runs now.
 * @set: Sets the thermal mode (the WMI method).
 * @data: The data of @get and @set.
 *
 * The check, @set and the record of the writer (last_writer) are done under
 * the lock: who reads last_writer after the thermal mode event of the firmware
 * waits for the record. Another process writing the thermal mode the firmware
 * runs changes nothing: it succeeds without @set and is not recorded (e.g.
 * power-profiles-daemon following the power profile of the desktop, which the
 * owner set to the thermal mode). A refused change is recorded (last_refused),
 * logged and told by the uevent of the parent with LEGION_REFUSED=<comm>,
 * LEGION_REFUSED_PID=<tgid> and LEGION_REFUSED_MODE=<mode>.
 *
 * Context: Process context, takes the lock of @owner, @get and @set may sleep.
 * Return: The result of @set, 0 for the thermal mode the firmware runs,
 * -EBUSY when another process owns the thermal mode.
 */
int legion_wmi_gz_owner_set(struct legion_wmi_gz_owner *owner,
			    const unsigned int mode,
			    int (*get)(void *data, unsigned int *mode),
			    int (*set)(void *data, unsigned int mode),
			    void *data)
{
	struct legion_wmi_gz_writer writer;
	unsigned int current_mode;
	pid_t tgid;
	int ret;

	scoped_guard(mutex, &owner->lock) {
		tgid = owner->tgid;

		if (!tgid || tgid == task_tgid_nr(current)) {
			ret = set(data, mode);
			if (!ret)
				legion_wmi_gz_owner_record(&owner->last_writer,
							   mode);
			return ret;
		}

		/* Not a change: nothing to refuse (the mode not readable: refused) */
		if (!get(data, &current_mode) && current_mode == mode)
			return 0;

		legion_wmi_gz_owner_record(&owner->last_refused, mode);
		writer = owner->last_refused;
	}

	legion_wmi_gz_owner_refused(owner, &writer, tgid);
	return -EBUSY;
}

/**
 * legion_wmi_gz_owner_show() - The text of an attribute of smart_fan.
 * @owner: The owner of the thermal mode.
 * @info: The attribute.
 * @buf: The buffer of the attribute.
 *
 * Context: Process context, takes the lock of @owner.
 * Return: The length of the text, an empty line when there is no owner /
 * writer.
 */
ssize_t legion_wmi_gz_owner_show(struct legion_wmi_gz_owner *owner,
				 const enum legion_wmi_gz_owner_info info,
				 char *buf)
{
	struct legion_wmi_gz_writer writer;
	char comm[TASK_COMM_LEN];
	pid_t tgid;

	scoped_guard(mutex, &owner->lock) {
		tgid = owner->tgid;
		memcpy(comm, owner->comm, sizeof(comm));
		writer = info == LEGION_WMI_GZ_LAST_REFUSED ?
				 owner->last_refused :
				 owner->last_writer;
	}

	if (info == LEGION_WMI_GZ_OWNER)
		return tgid ? sysfs_emit(buf, "%d %s\n", tgid, comm) :
			      sysfs_emit(buf, "\n");

	if (!writer.tgid)
		return sysfs_emit(buf, "\n");

	return sysfs_emit(buf, "%d %llu %u %s\n", writer.tgid, writer.time_ns,
			  writer.mode, writer.comm);
}

static int legion_wmi_gz_owner_open(struct inode *inode, struct file *file)
{
	struct legion_wmi_gz_owner *owner = legion_wmi_gz_owner_of(file);
	const pid_t tgid = task_tgid_nr(current);

	scoped_guard(mutex, &owner->lock) {
		if (owner->tgid)
			return -EBUSY;

		owner->tgid = tgid;
		get_task_comm(owner->comm, current->group_leader);
	}

	dev_info(owner->parent, "Thermal mode owned by %s (%d)\n",
		 current->group_leader->comm, tgid);

	return 0;
}

static int legion_wmi_gz_owner_release(struct inode *inode, struct file *file)
{
	struct legion_wmi_gz_owner *owner = legion_wmi_gz_owner_of(file);

	scoped_guard(mutex, &owner->lock) {
		owner->tgid = 0;
		memset(owner->comm, 0, sizeof(owner->comm));
	}

	dev_info(owner->parent, "Thermal mode released\n");
	return 0;
}

static const struct file_operations legion_wmi_gz_owner_fops = {
	.owner = THIS_MODULE,
	.open = legion_wmi_gz_owner_open,
	.release = legion_wmi_gz_owner_release,
	.llseek = noop_llseek,
};

/**
 * legion_wmi_gz_owner_init() - Initialize the owner of the thermal mode.
 * @owner: The owner of the thermal mode.
 * @parent: The Gamezone device.
 *
 * Early in the probe, before anything may set the thermal mode
 * (platform_profile, sysfs). The lock is destroyed by devres, also when the
 * probe fails.
 *
 * Return: 0 on success or an error code.
 */
int legion_wmi_gz_owner_init(struct legion_wmi_gz_owner *owner,
			     struct device *parent)
{
	owner->parent = parent;

	return devm_mutex_init(parent, &owner->lock);
}

/**
 * legion_wmi_gz_owner_register() - Register /dev/legion-power-mode.
 * @owner: The owner of the thermal mode.
 *
 * At the end of the probe. Optional: its failure is logged and does not fail
 * the driver (the power modes, Fn+Q, platform_profile), the thermal mode is
 * only not owned, the writers are still recorded.
 */
void legion_wmi_gz_owner_register(struct legion_wmi_gz_owner *owner)
{
	int ret;

	/* Root only: who holds it open owns the thermal mode */
	owner->dev.minor = MISC_DYNAMIC_MINOR;
	owner->dev.name = "legion-power-mode";
	owner->dev.fops = &legion_wmi_gz_owner_fops;
	owner->dev.mode = 0600;
	owner->dev.parent = owner->parent;

	/* this_device may be an error pointer after a failure: dev_registered */
	ret = misc_register(&owner->dev);
	if (ret) {
		dev_warn(owner->parent, "/dev/%s not registered: %d\n",
			 owner->dev.name, ret);
		return;
	}

	owner->dev_registered = true;
}

/**
 * legion_wmi_gz_owner_unregister() - Unregister /dev/legion-power-mode.
 * @owner: The owner of the thermal mode.
 *
 * In the remove, when it was registered.
 */
void legion_wmi_gz_owner_unregister(struct legion_wmi_gz_owner *owner)
{
	if (owner->dev_registered) {
		misc_deregister(&owner->dev);
		owner->dev_registered = false;
	}
}
