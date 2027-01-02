/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 *
 * The owner of the thermal mode and its writers. While a process holds
 * /dev/legion-power-mode open (the daemon of the toolkit), only it changes the
 * thermal mode by software (smart_fan current_value, platform_profile:
 * power-profiles-daemon, tuned, the desktop), the others get -EBUSY (a write of
 * the thermal mode the firmware runs succeeds: it changes nothing); the keys
 * (Fn+Q) and the firmware are not restricted. The owner is the open file:
 * released when it is closed, also when the process dies. The name of a
 * process is only told (log, the attributes, the uevent of a refused change),
 * it never decides.
 */
#ifndef LEGION_WMI_GAMEZONE_OWNER_H_
#define LEGION_WMI_GAMEZONE_OWNER_H_

#include <linux/miscdevice.h>
#include <linux/mutex.h>
#include <linux/sched.h>
#include <linux/types.h>

struct device;

/**
 * struct legion_wmi_gz_writer - A process which changed or was refused to
 *                               change the thermal mode.
 * @tgid: The process, 0: none.
 * @comm: The name of the process (its main thread).
 * @time_ns: The time of the change (CLOCK_BOOTTIME).
 * @mode: The thermal mode.
 */
struct legion_wmi_gz_writer {
	pid_t tgid;
	char comm[TASK_COMM_LEN];
	u64 time_ns;
	unsigned int mode;
};

/**
 * struct legion_wmi_gz_owner - The owner of the thermal mode and its writers,
 *                              in the driver data of the Gamezone interface.
 * @parent: The Gamezone device: the log, the uevent of a refused change.
 * @lock: Protects the fields below.
 * @dev: /dev/legion-power-mode.
 * @dev_registered: @dev is registered.
 * @tgid: The owner, 0: none.
 * @comm: Its name.
 * @last_writer: The last change of the thermal mode.
 * @last_refused: The last refused change of the thermal mode.
 */
struct legion_wmi_gz_owner {
	struct device *parent;
	struct mutex lock; /* the fields below */
	struct miscdevice dev;
	bool dev_registered;
	pid_t tgid;
	char comm[TASK_COMM_LEN];
	struct legion_wmi_gz_writer last_writer;
	struct legion_wmi_gz_writer last_refused;
};

/**
 * enum legion_wmi_gz_owner_info - The attributes of smart_fan.
 * @LEGION_WMI_GZ_OWNER: "<tgid> <comm>" of the owner.
 * @LEGION_WMI_GZ_LAST_WRITER: "<tgid> <boottime ns> <mode> <comm>" of the last
 *                             change.
 * @LEGION_WMI_GZ_LAST_REFUSED: The same of the last refused change.
 */
enum legion_wmi_gz_owner_info {
	LEGION_WMI_GZ_OWNER,
	LEGION_WMI_GZ_LAST_WRITER,
	LEGION_WMI_GZ_LAST_REFUSED,
};

int legion_wmi_gz_owner_init(struct legion_wmi_gz_owner *owner,
			     struct device *parent);
void legion_wmi_gz_owner_register(struct legion_wmi_gz_owner *owner);
void legion_wmi_gz_owner_unregister(struct legion_wmi_gz_owner *owner);
int legion_wmi_gz_owner_set(struct legion_wmi_gz_owner *owner,
			    unsigned int mode,
			    int (*get)(void *data, unsigned int *mode),
			    int (*set)(void *data, unsigned int mode),
			    void *data);
ssize_t legion_wmi_gz_owner_show(struct legion_wmi_gz_owner *owner,
				 enum legion_wmi_gz_owner_info info, char *buf);

#endif /* LEGION_WMI_GAMEZONE_OWNER_H_ */
