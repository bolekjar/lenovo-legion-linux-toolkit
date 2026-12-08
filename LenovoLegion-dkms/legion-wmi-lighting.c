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
 * The instances are logged (dynamic debug). The Y logo and the ports are offered
 * when the firmware has their instance with the control interface 1 and the
 * type 0 (the rule of Lenovo Legion Toolkit, e.g. the Y logo of Legion 5
 * 15ACH6H): firmware attributes
 * /sys/class/legion-firmware-attributes/legion-wmi-lighting-0/attributes/
 * {logo_light, ports_light}/{current_value, supported, type, display_name},
 * a write is read back and sends a uevent of the class device.
 */
#include "legion-wmi-lighting.h"
#include "legion-common.h"
#include "legion-firmware-attributes-class.h"
#include "legion-wmi-helpers.h"

#include <linux/acpi.h>
#include <linux/build_bug.h>
#include <linux/device.h>
#include <linux/idr.h>
#include <linux/kobject.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/sysfs.h>
#include <linux/wmi.h>

#define LEGION_WMI_LIGHTING_DATA_GUID "4DD5BD84-15A9-47E2-AD65-CC61A5C62FD0"
#define LEGION_WMI_LIGHTING_METHOD_GUID "8C5B9127-ECD4-4657-980F-851019F99CA5"

#define LEGION_WMI_LIGHTING_FW_ATTR_BASE_PATH "legion-wmi-lighting"

/* Light not present on the notebook (ASL WQA4: Lighting_Id 0xFF) */
#define LEGION_WMI_LIGHTING_ID_NONE 0xff

/* Light controlled by the firmware (LENOVO_LIGHTING_METHOD), switched on / off */
#define LEGION_WMI_LIGHTING_INTERFACE_FIRMWARE 1
#define LEGION_WMI_LIGHTING_TYPE_SWITCH 0

/* Methods of LENOVO_LIGHTING_METHOD (binary MOF) */
#define LEGION_WMI_LIGHTING_GET_CURRENT_STATUS 1
#define LEGION_WMI_LIGHTING_SET_CURRENT_STATUS 2

enum legion_wmi_lighting_light {
	LEGION_WMI_LIGHT_LOGO,
	LEGION_WMI_LIGHT_PORTS,
	LEGION_WMI_LIGHTS_COUNT
};

/* Lighting_Id of the lights (Lenovo Legion Toolkit: Y logo 3, ports 5) */
static const u8 legion_wmi_lighting_ids[LEGION_WMI_LIGHTS_COUNT] = { 3, 5 };

/*
 * Lights of the firmware found in the data block: set by the probe of the data
 * driver, registered before the method driver (legion_drivers[])
 */
static bool legion_wmi_lighting_present[LEGION_WMI_LIGHTS_COUNT];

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
 * Read and log the instances of the data block
 */
static int legion_wmi_lighting_data_read(struct wmi_device *wdev)
{
	const int count = wmidev_instance_count(wdev);
	struct legion_wmi_lighting_data data;

	if (count <= 0)
		return -ENODEV;

	for (int idx = 0; idx < count; idx++) {
		union acpi_object *obj __free(kfree) =
			wmidev_block_query(wdev, idx);

		if (legion_wmi_block_read(obj, &data, sizeof(data),
					  legion_wmi_lighting_fields,
					  ARRAY_SIZE(legion_wmi_lighting_fields))) {
			dev_dbg(&wdev->dev, "light %d: no data\n", idx);
			continue;
		}

		if (data.id == LEGION_WMI_LIGHTING_ID_NONE) {
			dev_dbg(&wdev->dev, "light %d: not present\n", idx);
			continue;
		}

		dev_dbg(&wdev->dev,
			"light %d: ID %u, control interface %u, type %u, states %u, default state %u, brightness levels %u, default brightness %u\n",
			idx, data.id, data.control_interface, data.type,
			data.state_type_num, data.default_state,
			data.brightness_level, data.default_brightness_level);

		if (data.control_interface != LEGION_WMI_LIGHTING_INTERFACE_FIRMWARE ||
		    data.type != LEGION_WMI_LIGHTING_TYPE_SWITCH)
			continue;

		for (int light = 0; light < LEGION_WMI_LIGHTS_COUNT; light++)
			if (data.id == legion_wmi_lighting_ids[light])
				WRITE_ONCE(legion_wmi_lighting_present[light], true);
	}

	return 0;
}

static int legion_wmi_lighting_data_probe(struct wmi_device *wdev,
					  const void *context)
{
	return legion_wmi_lighting_data_read(wdev);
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

struct legion_wmi_lighting_priv {
	struct wmi_device *wdev;
	struct device *fw_attr_dev;
	struct kset *fw_attr_kset;
	struct mutex mutex; /* serializes a write and its read back */
	bool groups[LEGION_WMI_LIGHTS_COUNT]; /* groups created */
	int ida_id;
};

static DEFINE_IDA(legion_wmi_lighting_ida);

/*
 * Get_Lighting_Current_Status: Current_State_Type of a light (the firmware
 * returns the state and the brightness level, an integer for an unknown light)
 */
static int legion_wmi_lighting_get(struct legion_wmi_lighting_priv *priv,
				   enum legion_wmi_lighting_light light,
				   u8 *state)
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
	return 0;
}

/*
 * Set_Lighting_Current_Status: the state of a light, the brightness level 0
 * (the same as Lenovo Legion Toolkit), read back
 */
static int legion_wmi_lighting_set(struct legion_wmi_lighting_priv *priv,
				   enum legion_wmi_lighting_light light,
				   u8 state)
{
	u8 args[3] = { legion_wmi_lighting_ids[light], state, 0 };
	u8 current_state;
	int err;

	guard(mutex)(&priv->mutex);

	err = legion_wmi_dev_evaluate_int(priv->wdev, 0,
					  LEGION_WMI_LIGHTING_SET_CURRENT_STATUS,
					  args, sizeof(args), NULL);
	if (err)
		return err;

	err = legion_wmi_lighting_get(priv, light, &current_state);
	if (err)
		return err;

	return current_state == state ? 0 : -EIO;
}

/*
 * Notify user space about a changed light (EVENT_TYPE: legion_events_type,
 * EVENT_VALUE: state)
 */
static void legion_wmi_lighting_send_event(struct legion_wmi_lighting_priv *priv,
					   enum legion_wmi_lighting_light light,
					   unsigned int value)
{
	char event_type[32];
	char event_value[32];
	char *envp[] = { event_type, event_value, NULL };

	snprintf(event_type, sizeof(event_type), "EVENT_TYPE=%u",
		 (unsigned int)LEGION_WMI_LIGHTING_LOGO + light);
	snprintf(event_value, sizeof(event_value), "EVENT_VALUE=%u", value);

	if (kobject_uevent_env(&priv->fw_attr_dev->kobj, KOBJ_CHANGE, envp))
		dev_err(priv->fw_attr_dev,
			"Failed to send uevent for attribute change\n");
}

static struct legion_wmi_lighting_priv *
legion_wmi_lighting_priv(struct kobject *kobj)
{
	/* kobj is the kset "attributes", its parent the class device */
	return dev_get_drvdata(kobj_to_dev(kobj->parent));
}

static ssize_t legion_wmi_lighting_current_show(struct kobject *kobj,
						char *buf,
						enum legion_wmi_lighting_light light)
{
	struct legion_wmi_lighting_priv *priv = legion_wmi_lighting_priv(kobj);
	u8 state;
	int err;

	if (!priv)
		return -ENODEV;

	err = legion_wmi_lighting_get(priv, light, &state);
	if (err)
		return err;

	return sysfs_emit(buf, "%u\n", state);
}

static ssize_t legion_wmi_lighting_current_store(struct kobject *kobj,
						 const char *buf, size_t count,
						 enum legion_wmi_lighting_light light)
{
	struct legion_wmi_lighting_priv *priv = legion_wmi_lighting_priv(kobj);
	unsigned int value;
	int err;

	if (!priv)
		return -ENODEV;

	err = kstrtouint(buf, 10, &value);
	if (err)
		return err;

	if (value > 1)
		return -EINVAL;

	err = legion_wmi_lighting_set(priv, light, value);
	if (err)
		return err;

	legion_wmi_lighting_send_event(priv, light, value);

	return count;
}

/*
 * Group of a light: current_value (0 off, 1 on), supported, type, display_name
 */
#define LEGION_WMI_LIGHTING_LIGHT(_name, _light, _label)                         \
	static ssize_t func_##_name##_current_get(struct kobject *kobj,          \
						  struct kobj_attribute *kattr,  \
						  char *buf)                     \
	{                                                                        \
		return legion_wmi_lighting_current_show(kobj, buf, _light);      \
	}                                                                        \
	static ssize_t func_##_name##_current_set(struct kobject *kobj,          \
						  struct kobj_attribute *kattr,  \
						  const char *buf, size_t count) \
	{                                                                        \
		return legion_wmi_lighting_current_store(kobj, buf, count,       \
							 _light);                \
	}                                                                        \
	static struct kobj_attribute kobj_attr_##_name##_current =               \
		LEGION_WMI_ATTR_RW(current_value, _name##_current);              \
	LEGION_WMI_KOBJ_ATTR_RO_STATIC_STRING(supported, "1",                    \
					      _name##_supported);                \
	LEGION_WMI_KOBJ_ATTR_RO_STATIC_STRING(type, "boolean", _name##_type);    \
	LEGION_WMI_KOBJ_ATTR_RO_STATIC_STRING(display_name, _label,              \
					      _name##_display_name);             \
	static struct attribute *legion_wmi_lighting_##_name##_attrs[] = {       \
		&kobj_attr_##_name##_current.attr,                               \
		&kobj_attr_##_name##_supported.attr,                             \
		&kobj_attr_##_name##_type.attr,                                  \
		&kobj_attr_##_name##_display_name.attr,                          \
		NULL                                                             \
	}

LEGION_WMI_LIGHTING_LIGHT(logo_light, LEGION_WMI_LIGHT_LOGO, "Y logo light");
LEGION_WMI_LIGHTING_LIGHT(ports_light, LEGION_WMI_LIGHT_PORTS,
			  "Ports light");

static const struct attribute_group
	legion_wmi_lighting_groups[LEGION_WMI_LIGHTS_COUNT] = {
		{ .name = "logo_light",
		  .attrs = legion_wmi_lighting_logo_light_attrs },
		{ .name = "ports_light",
		  .attrs = legion_wmi_lighting_ports_light_attrs },
	};

static void legion_wmi_lighting_fw_attr_remove(struct legion_wmi_lighting_priv *priv)
{
	for (int light = 0; light < LEGION_WMI_LIGHTS_COUNT; light++)
		if (priv->groups[light])
			sysfs_remove_group(&priv->fw_attr_kset->kobj,
					   &legion_wmi_lighting_groups[light]);

	kset_unregister(priv->fw_attr_kset);
	device_unregister(priv->fw_attr_dev);
	ida_free(&legion_wmi_lighting_ida, priv->ida_id);
}

/*
 * The groups of the lights of the firmware which answer the current state
 */
static int legion_wmi_lighting_fw_attr_add(struct legion_wmi_lighting_priv *priv)
{
	int err;

	priv->ida_id = ida_alloc(&legion_wmi_lighting_ida, GFP_KERNEL);
	if (priv->ida_id < 0)
		return priv->ida_id;

	priv->fw_attr_dev = device_create(&legion_firmware_attributes_class,
					  NULL, MKDEV(0, 0), priv, "%s-%u",
					  LEGION_WMI_LIGHTING_FW_ATTR_BASE_PATH,
					  priv->ida_id);
	if (IS_ERR(priv->fw_attr_dev)) {
		err = PTR_ERR(priv->fw_attr_dev);
		goto err_free_ida;
	}

	priv->fw_attr_kset = kset_create_and_add(LEGION_FW_ATTR_KSET_NAME, NULL,
						 &priv->fw_attr_dev->kobj);
	if (!priv->fw_attr_kset) {
		err = -ENOMEM;
		goto err_unregister_fw_attr_dev;
	}

	for (int light = 0; light < LEGION_WMI_LIGHTS_COUNT; light++) {
		u8 state;

		if (!READ_ONCE(legion_wmi_lighting_present[light]))
			continue;

		err = legion_wmi_lighting_get(priv, light, &state);
		if (err) {
			dev_dbg(&priv->wdev->dev,
				"light ID %u not offered, its state can not be read: %d\n",
				legion_wmi_lighting_ids[light], err);
			continue;
		}

		err = sysfs_create_group(&priv->fw_attr_kset->kobj,
					 &legion_wmi_lighting_groups[light]);
		if (err) {
			legion_wmi_lighting_fw_attr_remove(priv);
			return err;
		}

		priv->groups[light] = true;
	}

	return 0;

err_unregister_fw_attr_dev:
	device_unregister(priv->fw_attr_dev);
err_free_ida:
	ida_free(&legion_wmi_lighting_ida, priv->ida_id);
	return err;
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

	return legion_wmi_lighting_fw_attr_add(priv);
}

static void legion_wmi_lighting_method_remove(struct wmi_device *wdev)
{
	struct legion_wmi_lighting_priv *priv = dev_get_drvdata(&wdev->dev);

	legion_wmi_lighting_fw_attr_remove(priv);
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
