/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#ifndef LEGION_DEBUGFS_H_
#define LEGION_DEBUGFS_H_

#include <linux/compiler_attributes.h>
#include <linux/debugfs.h>
#include <linux/types.h>

struct device;
union acpi_object;

/**
 * struct legion_firmware_data - Text of the data a driver read from the firmware
 * @blob: The text for debugfs (data, size: its length).
 * @capacity: Size of the text buffer, it grows with the text.
 * @dev: The device of the buffer (devm).
 */
struct legion_firmware_data {
	struct debugfs_blob_wrapper blob;
	size_t capacity;
	struct device *dev;
};

void legion_debugfs_init(void);
void legion_debugfs_exit(void);

int legion_firmware_data_init(struct device *dev,
			      struct legion_firmware_data *data);
__printf(2, 3) void legion_firmware_data_printf(struct legion_firmware_data *data,
						const char *fmt, ...);
void legion_firmware_data_add_block(struct legion_firmware_data *data,
				    int instance,
				    const union acpi_object *obj);
void legion_firmware_data_publish(struct device *dev,
				  struct legion_firmware_data *data);
void legion_firmware_data_remove(struct device *dev);

#endif /* LEGION_DEBUGFS_H_ */
