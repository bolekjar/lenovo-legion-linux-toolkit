// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 *
 * Lights of the notebook controlled by the firmware: WMI data block
 * LENOVO_LIGHTING_DATA (binary MOF, ASL WQA4), one instance for each light
 * (keyboard, Y logo, ports, ...). Lenovo Legion Toolkit switches the Y logo
 * (ID 3) and the ports (ID 5) by LENOVO_LIGHTING_METHOD
 * (Get / Set_Lighting_Current_Status). A light of the control interface 0 is
 * controlled by USB (RGB keyboard, Lenovo Spectrum), not by the firmware.
 *
 * The instances are in debugfs (legion-debugfs.c). The Y logo, the ports and the
 * keyboard backlight are offered when the firmware has their instance with the
 * control interface 1 and the type 0 (the rule of Lenovo Legion Toolkit for the
 * Y logo and the ports, e.g. the Y logo of Legion 5 15ACH6H; the white keyboard
 * backlight of the same notebook, ASL WQA4 with the keyboard type STYP 2, an
 * RGB keyboard has the control interface 0): firmware attributes
 * /sys/class/legion-firmware-attributes/legion-wmi-lighting-0/attributes/
 * {logo_light, ports_light, keyboard_backlight}/{current_value, ...}, a write is
 * read back (legion-wmi-lighting-sysfs.c).
 *
 * The keyboard backlight is set by the brightness level, 1 off, 2 low, 3 high
 * with the state 1 (LenovoLegionLinux on BIOS GKCN, Lenovo Legion Toolkit;
 * Fn+Space reports off, 1, 2); its value is the level - 1 (0 off).
 */
#include "legion-wmi-lighting.h"
#include "legion-wmi-lighting-sysfs.h"
#include "legion-debugfs.h"
#include "legion-wmi-helpers.h"

#include <linux/acpi.h>
#include <linux/build_bug.h>
#include <linux/cleanup.h>
#include <linux/device.h>
#include <linux/minmax.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/wmi.h>

#define LEGION_WMI_LIGHTING_DATA_GUID "4DD5BD84-15A9-47E2-AD65-CC61A5C62FD0"
#define LEGION_WMI_LIGHTING_METHOD_GUID "8C5B9127-ECD4-4657-980F-851019F99CA5"

/* Light not present on the notebook (ASL WQA4: Lighting_Id 0xFF) */
#define LEGION_WMI_LIGHTING_ID_NONE 0xff

/* Light controlled by the firmware (LENOVO_LIGHTING_METHOD), switched on / off */
#define LEGION_WMI_LIGHTING_INTERFACE_FIRMWARE 1
#define LEGION_WMI_LIGHTING_TYPE_SWITCH 0

/* Methods of LENOVO_LIGHTING_METHOD (binary MOF) */
#define LEGION_WMI_LIGHTING_GET_CURRENT_STATUS 1
#define LEGION_WMI_LIGHTING_SET_CURRENT_STATUS 2

/* Lighting_Id of the lights (Lenovo Legion Toolkit: Y logo 3, ports 5, keyboard 0) */
static const u8 legion_wmi_lighting_ids[LEGION_WMI_LIGHTS_COUNT] = { 3, 5, 0 };

/*
 * Lights of the firmware found in the data block and the brightness levels of
 * the keyboard backlight: set by the probe of the data driver, registered
 * before the method driver (legion_drivers[])
 */
static bool legion_wmi_lighting_present[LEGION_WMI_LIGHTS_COUNT];
static u8 legion_wmi_lighting_levels[LEGION_WMI_LIGHTS_COUNT];

/* Brightness level of the keyboard backlight switched off */
#define LEGION_WMI_LIGHTING_LEVEL_OFF 1

/*
 * Instance of the data block (binary MOF and ASL LTDA)
 */
struct legion_wmi_lighting_data {
	u8 id; /* Lighting_Id */
	u8 control_interface; /* Control_Interface */
	u8 type; /* Lighting_Type */
	u8 state_type_num; /* State_Type_Num */
	u8 default_state; /* Default_State */
	u8 brightness_level; /* Brightness_Level */
	u8 default_brightness_level; /* Default_Brightness_Level */
} __packed;
static_assert(sizeof(struct legion_wmi_lighting_data) == 7);

/* Fields of LENOVO_LIGHTING_DATA (binary MOF): seven uint8 */
static const u8 legion_wmi_lighting_fields[] = { 1, 1, 1, 1, 1, 1, 1 };

/*
 * Read the instances of the data block, for the diagnostics as the firmware
 * returned them and as the driver took them (debugfs firmware_data)
 */
static int legion_wmi_lighting_data_read(struct wmi_device *wdev,
					 struct legion_firmware_data *firmware)
{
	const int count = wmidev_instance_count(wdev);
	struct legion_wmi_lighting_data data;

	if (count <= 0)
		return -ENODEV;

	for (int idx = 0; idx < count; idx++) {
		union acpi_object *obj __free(kfree) =
			wmidev_block_query(wdev, idx);

		legion_firmware_data_add_block(firmware, idx, obj);

		if (legion_wmi_block_read(obj, &data, sizeof(data),
					  legion_wmi_lighting_fields,
					  ARRAY_SIZE(legion_wmi_lighting_fields))) {
			legion_firmware_data_printf(firmware, "  light: no data\n");
			continue;
		}

		if (data.id == LEGION_WMI_LIGHTING_ID_NONE) {
			legion_firmware_data_printf(firmware, "  light: not present\n");
			continue;
		}

		legion_firmware_data_printf(firmware,
					    "  light: ID %u, control interface %u, type %u, states %u, default state %u, brightness levels %u, default brightness %u\n",
					    data.id, data.control_interface,
					    data.type, data.state_type_num,
					    data.default_state,
					    data.brightness_level,
					    data.default_brightness_level);

		if (data.control_interface != LEGION_WMI_LIGHTING_INTERFACE_FIRMWARE ||
		    data.type != LEGION_WMI_LIGHTING_TYPE_SWITCH)
			continue;

		for (int light = 0; light < LEGION_WMI_LIGHTS_COUNT; light++) {
			if (data.id != legion_wmi_lighting_ids[light])
				continue;

			/* The keyboard backlight: off and at least one level */
			if (light == LEGION_WMI_LIGHT_KEYBOARD &&
			    data.brightness_level < 2)
				continue;

			WRITE_ONCE(legion_wmi_lighting_levels[light],
				   data.brightness_level);
			WRITE_ONCE(legion_wmi_lighting_present[light], true);
		}
	}

	return 0;
}

static int legion_wmi_lighting_data_probe(struct wmi_device *wdev,
					  const void *context)
{
	struct legion_firmware_data *firmware;
	int err;

	firmware = devm_kzalloc(&wdev->dev, sizeof(*firmware), GFP_KERNEL);
	if (!firmware)
		return -ENOMEM;

	err = legion_firmware_data_init(&wdev->dev, firmware);
	if (err)
		return err;

	err = legion_wmi_lighting_data_read(wdev, firmware);
	if (err)
		return err;

	legion_firmware_data_publish(&wdev->dev, firmware);
	return 0;
}

static void legion_wmi_lighting_data_remove(struct wmi_device *wdev)
{
	legion_firmware_data_remove(&wdev->dev);
}

static const struct wmi_device_id legion_wmi_lighting_data_id_table[] = {
	{ LEGION_WMI_LIGHTING_DATA_GUID, NULL },
	{}
};

static struct wmi_driver legion_wmi_lighting_data_driver = {
	.driver = {
		.name = "legion_wmi_lighting_data",
		.probe_type = PROBE_FORCE_SYNCHRONOUS,
	},
	.id_table = legion_wmi_lighting_data_id_table,
	.probe = legion_wmi_lighting_data_probe,
	.remove = legion_wmi_lighting_data_remove,
	.no_singleton = true,
};

int legion_wmi_lighting_data_driver_init(void)
{
	return wmi_driver_register(&legion_wmi_lighting_data_driver);
}

void legion_wmi_lighting_data_driver_exit(void)
{
	wmi_driver_unregister(&legion_wmi_lighting_data_driver);
}

/*
 * Get_Lighting_Current_Status: the state and the brightness level of a light
 * (an integer for an unknown light)
 */
static int legion_wmi_lighting_read(struct legion_wmi_lighting_priv *priv,
				    enum legion_wmi_lighting_light light,
				    u8 *state, u8 *level)
{
	u8 id = legion_wmi_lighting_ids[light];
	u8 result[8] = {};
	size_t length = 0;
	int err;

	err = legion_wmi_dev_evaluate_bytes(priv->wdev, 0,
					    LEGION_WMI_LIGHTING_GET_CURRENT_STATUS,
					    &id, sizeof(id), result,
					    sizeof(result), &length);
	if (err)
		return err;

	if (length != 2)
		return -ENXIO;

	*state = result[0];
	*level = result[1];
	return 0;
}

/**
 * legion_wmi_lighting_max() - Maximal value of a light
 * @light: The light.
 *
 * Return: 1 for a light switched on / off, the brightness levels - 1 of the
 * keyboard backlight (0 off).
 */
unsigned int legion_wmi_lighting_max(enum legion_wmi_lighting_light light)
{
	if (light == LEGION_WMI_LIGHT_KEYBOARD)
		return READ_ONCE(legion_wmi_lighting_levels[light]) - 1;

	return 1;
}

/**
 * legion_wmi_lighting_get() - Current value of a light
 * @priv: The driver data.
 * @light: The light.
 * @value: Receives the value: the state (0 off, 1 on), of the keyboard
 *         backlight the brightness level - 1 (0 also when its state is off).
 *
 * Return: 0, -ENXIO for another answer, or an error of the WMI method.
 */
int legion_wmi_lighting_get(struct legion_wmi_lighting_priv *priv,
			    enum legion_wmi_lighting_light light,
			    unsigned int *value)
{
	u8 state, level;
	int err;

	err = legion_wmi_lighting_read(priv, light, &state, &level);
	if (err)
		return err;

	if (light != LEGION_WMI_LIGHT_KEYBOARD) {
		*value = state;
		return 0;
	}

	*value = state && level > LEGION_WMI_LIGHTING_LEVEL_OFF ?
			 min_t(unsigned int, level - LEGION_WMI_LIGHTING_LEVEL_OFF,
			       legion_wmi_lighting_max(light)) :
			 0;
	return 0;
}

/**
 * legion_wmi_lighting_set() - Set the value of a light
 * @priv: The driver data.
 * @light: The light.
 * @value: The value (legion_wmi_lighting_get()), at most
 *         legion_wmi_lighting_max().
 *
 * Set_Lighting_Current_Status: the state with the brightness level 0 (the same
 * as Lenovo Legion Toolkit), the keyboard backlight with the state 1 and the
 * brightness level value + 1; the value is read back.
 *
 * Return: 0, -EINVAL over the maximum, -EIO when the firmware did not apply it,
 * or an error of the WMI method.
 */
int legion_wmi_lighting_set(struct legion_wmi_lighting_priv *priv,
			    enum legion_wmi_lighting_light light,
			    unsigned int value)
{
	const bool keyboard = light == LEGION_WMI_LIGHT_KEYBOARD;
	u8 args[3] = { legion_wmi_lighting_ids[light] };
	unsigned int current_value;
	int err;

	if (value > legion_wmi_lighting_max(light))
		return -EINVAL;

	args[1] = keyboard ? 1 : value;
	args[2] = keyboard ? value + LEGION_WMI_LIGHTING_LEVEL_OFF : 0;

	guard(mutex)(&priv->mutex);

	err = legion_wmi_dev_evaluate_int(priv->wdev, 0,
					  LEGION_WMI_LIGHTING_SET_CURRENT_STATUS,
					  args, sizeof(args), NULL);
	if (err)
		return err;

	err = legion_wmi_lighting_get(priv, light, &current_value);
	if (err)
		return err;

	return current_value == value ? 0 : -EIO;
}

/**
 * legion_wmi_lighting_offered() - Whether a light is offered
 * @priv: The driver data.
 * @light: The light.
 *
 * Return: true when the firmware controls the light (its instance of the data
 * block) and answers its current state.
 */
bool legion_wmi_lighting_offered(struct legion_wmi_lighting_priv *priv,
				 enum legion_wmi_lighting_light light)
{
	unsigned int value;
	int err;

	if (!READ_ONCE(legion_wmi_lighting_present[light]))
		return false;

	err = legion_wmi_lighting_get(priv, light, &value);
	if (err) {
		dev_dbg(&priv->wdev->dev,
			"light ID %u not offered, its state can not be read: %d\n",
			legion_wmi_lighting_ids[light], err);
		return false;
	}

	return true;
}

static int legion_wmi_lighting_method_probe(struct wmi_device *wdev,
					    const void *context)
{
	struct legion_wmi_lighting_priv *priv;
	bool any = false;
	int err;

	for (int light = 0; light < LEGION_WMI_LIGHTS_COUNT; light++)
		any |= READ_ONCE(legion_wmi_lighting_present[light]);

	/* No light of the firmware (e.g. all lights by USB, Legion Pro 7 16IAX10H) */
	if (!any)
		return -ENODEV;

	priv = devm_kzalloc(&wdev->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	err = devm_mutex_init(&wdev->dev, &priv->mutex);
	if (err)
		return err;

	priv->wdev = wdev;
	dev_set_drvdata(&wdev->dev, priv);

	return legion_wmi_lighting_sysfs_init(priv);
}

static void legion_wmi_lighting_method_remove(struct wmi_device *wdev)
{
	struct legion_wmi_lighting_priv *priv = dev_get_drvdata(&wdev->dev);

	legion_wmi_lighting_sysfs_exit(priv);
}

static const struct wmi_device_id legion_wmi_lighting_method_id_table[] = {
	{ LEGION_WMI_LIGHTING_METHOD_GUID, NULL },
	{}
};

static struct wmi_driver legion_wmi_lighting_method_driver = {
	.driver = {
		.name = "legion_wmi_lighting_method",
		.probe_type = PROBE_FORCE_SYNCHRONOUS,
	},
	.id_table = legion_wmi_lighting_method_id_table,
	.probe = legion_wmi_lighting_method_probe,
	.remove = legion_wmi_lighting_method_remove,
	.no_singleton = true,
};

int legion_wmi_lighting_method_driver_init(void)
{
	return wmi_driver_register(&legion_wmi_lighting_method_driver);
}

void legion_wmi_lighting_method_driver_exit(void)
{
	wmi_driver_unregister(&legion_wmi_lighting_method_driver);
}

MODULE_DEVICE_TABLE(wmi, legion_wmi_lighting_data_id_table);
MODULE_DEVICE_TABLE(wmi, legion_wmi_lighting_method_id_table);
