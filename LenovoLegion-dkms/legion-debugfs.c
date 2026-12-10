// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 *
 * The data the drivers read from the firmware (the instances of the WMI data blocks as the firmware returned them and
 * as the driver took them), for the diagnostics: /sys/kernel/debug/lenovo_legion/<device>/firmware_data, read only.
 * The text is made once by the probe of the driver, a read does not call the firmware.
 */
#include "legion-debugfs.h"

#include <linux/acpi.h>
#include <linux/device.h>
#include <linux/kernel.h>
#include <linux/minmax.h>
#include <linux/slab.h>
#include <linux/sprintf.h>

#define LEGION_DEBUGFS_ROOT "lenovo_legion"
#define LEGION_FIRMWARE_DATA_NAME "firmware_data"
/* First size of the text, doubled when the text needs more (e.g. 15 rows of the fan table of 16IAX10H) */
#define LEGION_FIRMWARE_DATA_SIZE PAGE_SIZE

/* Bytes of a line of the hex dump of a buffer */
#define LEGION_FIRMWARE_DATA_LINE 16

static struct dentry *legion_debugfs_root;

void legion_debugfs_init(void)
{
	legion_debugfs_root = debugfs_create_dir(LEGION_DEBUGFS_ROOT, NULL);
}

void legion_debugfs_exit(void)
{
	debugfs_remove(legion_debugfs_root);
	legion_debugfs_root = NULL;
}

/**
 * legion_firmware_data_init() - Allocate the text of the firmware data
 * @dev: The device (devm).
 * @data: The firmware data.
 *
 * Return: 0, or -ENOMEM.
 */
int legion_firmware_data_init(struct device *dev,
			      struct legion_firmware_data *data)
{
	data->blob.data = devm_kzalloc(dev, LEGION_FIRMWARE_DATA_SIZE, GFP_KERNEL);
	if (!data->blob.data)
		return -ENOMEM;

	data->blob.size = 0;
	data->capacity = LEGION_FIRMWARE_DATA_SIZE;
	data->dev = dev;
	return 0;
}

/*
 * Room for a text of the length in the buffer (with its terminating zero), false when the buffer can not grow
 */
static bool legion_firmware_data_reserve(struct legion_firmware_data *data,
					 size_t length)
{
	size_t capacity = data->capacity;
	void *text;

	if (data->blob.size + length < capacity)
		return true;

	while (data->blob.size + length >= capacity)
		capacity *= 2;

	text = devm_krealloc(data->dev, data->blob.data, capacity, GFP_KERNEL);
	if (!text)
		return false;

	data->blob.data = text;
	data->capacity = capacity;
	return true;
}

/**
 * legion_firmware_data_printf() - Append a text to the firmware data
 * @data: The firmware data (without the text: nothing).
 * @fmt: The format.
 *
 * The buffer grows with the text; only when it can not grow, the text is cut.
 */
void legion_firmware_data_printf(struct legion_firmware_data *data,
				 const char *fmt, ...)
{
	va_list args;
	int length;

	if (!data->blob.data)
		return;

	va_start(args, fmt);
	length = vsnprintf(NULL, 0, fmt, args);
	va_end(args);

	if (length <= 0)
		return;

	legion_firmware_data_reserve(data, length);

	va_start(args, fmt);
	data->blob.size += vscnprintf((char *)data->blob.data + data->blob.size,
				      data->capacity - data->blob.size, fmt,
				      args);
	va_end(args);
}

/**
 * legion_firmware_data_add_block() - Append an instance of a WMI data block
 * @data: The firmware data.
 * @instance: The instance.
 * @obj: The ACPI object of the instance (wmidev_block_query()), NULL: no data.
 *
 * A buffer as its bytes (hex), a package as its elements (integers).
 */
void legion_firmware_data_add_block(struct legion_firmware_data *data,
				    int instance,
				    const union acpi_object *obj)
{
	if (!obj) {
		legion_firmware_data_printf(data, "instance %d: no data\n",
					    instance);
		return;
	}

	switch (obj->type) {
	case ACPI_TYPE_BUFFER:
		legion_firmware_data_printf(data,
					    "instance %d: buffer of %u bytes\n",
					    instance, obj->buffer.length);

		for (u32 offset = 0; offset < obj->buffer.length;
		     offset += LEGION_FIRMWARE_DATA_LINE) {
			const u32 length = min_t(u32, LEGION_FIRMWARE_DATA_LINE,
						 obj->buffer.length - offset);

			legion_firmware_data_printf(data, "  %04x: %*ph\n",
						    offset, (int)length,
						    obj->buffer.pointer + offset);
		}
		break;
	case ACPI_TYPE_PACKAGE:
		legion_firmware_data_printf(data,
					    "instance %d: package of %u elements:",
					    instance, obj->package.count);

		for (u32 i = 0; i < obj->package.count; i++) {
			const union acpi_object *element =
				&obj->package.elements[i];

			if (element->type == ACPI_TYPE_INTEGER)
				legion_firmware_data_printf(data, " 0x%llx",
							    element->integer.value);
			else
				legion_firmware_data_printf(data, " (type %u)",
							    element->type);
		}

		legion_firmware_data_printf(data, "\n");
		break;
	case ACPI_TYPE_INTEGER:
		legion_firmware_data_printf(data, "instance %d: integer 0x%llx\n",
					    instance, obj->integer.value);
		break;
	default:
		legion_firmware_data_printf(data, "instance %d: object type %u\n",
					    instance, obj->type);
		break;
	}
}

/**
 * legion_firmware_data_publish() - Show the firmware data in debugfs
 * @dev: The device (the name of the directory).
 * @data: The firmware data, valid until legion_firmware_data_remove().
 */
void legion_firmware_data_publish(struct device *dev,
				  struct legion_firmware_data *data)
{
	struct dentry *dir;

	if (!data->blob.data)
		return;

	dir = debugfs_create_dir(dev_name(dev), legion_debugfs_root);
	debugfs_create_blob(LEGION_FIRMWARE_DATA_NAME, 0400, dir, &data->blob);
}

/**
 * legion_firmware_data_remove() - Remove the firmware data of a device from debugfs
 * @dev: The device.
 */
void legion_firmware_data_remove(struct device *dev)
{
	debugfs_lookup_and_remove(dev_name(dev), legion_debugfs_root);
}
