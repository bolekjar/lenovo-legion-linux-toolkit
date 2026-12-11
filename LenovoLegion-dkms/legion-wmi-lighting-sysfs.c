// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 *
 * Firmware attributes of the lights of the firmware (legion-wmi-lighting.c):
 * /sys/class/legion-firmware-attributes/legion-wmi-lighting-0/attributes/
 * {logo_light, ports_light}/{current_value, supported, type, display_name}, only
 * the lights offered; a write sends a uevent (EVENT_TYPE 5000 - 5999).
 */
#include "legion-common.h"
#include "legion-firmware-attributes-class.h"
#include "legion-wmi-helpers.h"
#include "legion-wmi-lighting-sysfs.h"
#include "legion-wmi-lighting.h"

#include <linux/device.h>
#include <linux/idr.h>
#include <linux/kobject.h>
#include <linux/sysfs.h>
#include <linux/wmi.h>

#define LEGION_WMI_LIGHTING_FW_ATTR_BASE_PATH "legion-wmi-lighting"

static DEFINE_IDA(legion_wmi_lighting_ida);

/*
 * Notify user space about a changed light (EVENT_TYPE: legion_events_type,
 * EVENT_VALUE: the value)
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
	unsigned int value;
	int err;

	if (!priv)
		return -ENODEV;

	err = legion_wmi_lighting_get(priv, light, &value);
	if (err)
		return err;

	return sysfs_emit(buf, "%u\n", value);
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

/*
 * Keyboard backlight: current_value 0 (off) .. max_value (the brightness
 * levels of the firmware - 1), min_value, max_value, supported, type,
 * display_name
 */
static ssize_t func_keyboard_backlight_current_get(struct kobject *kobj,
						   struct kobj_attribute *kattr,
						   char *buf)
{
	return legion_wmi_lighting_current_show(kobj, buf,
						LEGION_WMI_LIGHT_KEYBOARD);
}

static ssize_t func_keyboard_backlight_current_set(struct kobject *kobj,
						   struct kobj_attribute *kattr,
						   const char *buf, size_t count)
{
	return legion_wmi_lighting_current_store(kobj, buf, count,
						 LEGION_WMI_LIGHT_KEYBOARD);
}

static ssize_t func_keyboard_backlight_max_show(struct kobject *kobj,
						struct kobj_attribute *kattr,
						char *buf)
{
	return sysfs_emit(buf, "%u\n",
			  legion_wmi_lighting_max(LEGION_WMI_LIGHT_KEYBOARD));
}

static struct kobj_attribute kobj_attr_keyboard_backlight_current =
	LEGION_WMI_ATTR_RW(current_value, keyboard_backlight_current);
static struct kobj_attribute kobj_attr_keyboard_backlight_max =
	LEGION_WMI_ATTR_RO(max_value, keyboard_backlight_max);
LEGION_WMI_KOBJ_ATTR_RO_STATIC_STRING(min_value, "0", keyboard_backlight_min);
LEGION_WMI_KOBJ_ATTR_RO_STATIC_STRING(supported, "1",
				      keyboard_backlight_supported);
LEGION_WMI_KOBJ_ATTR_RO_STATIC_STRING(type, "integer", keyboard_backlight_type);
LEGION_WMI_KOBJ_ATTR_RO_STATIC_STRING(display_name, "Keyboard backlight",
				      keyboard_backlight_display_name);

static struct attribute *legion_wmi_lighting_keyboard_backlight_attrs[] = {
	&kobj_attr_keyboard_backlight_current.attr,
	&kobj_attr_keyboard_backlight_min.attr,
	&kobj_attr_keyboard_backlight_max.attr,
	&kobj_attr_keyboard_backlight_supported.attr,
	&kobj_attr_keyboard_backlight_type.attr,
	&kobj_attr_keyboard_backlight_display_name.attr,
	NULL
};

static const struct attribute_group
	legion_wmi_lighting_groups[LEGION_WMI_LIGHTS_COUNT] = {
		{ .name = "logo_light",
		  .attrs = legion_wmi_lighting_logo_light_attrs },
		{ .name = "ports_light",
		  .attrs = legion_wmi_lighting_ports_light_attrs },
		{ .name = "keyboard_backlight",
		  .attrs = legion_wmi_lighting_keyboard_backlight_attrs },
	};

/**
 * legion_wmi_lighting_sysfs_exit() - Unregister the firmware attributes
 * @priv: The driver data.
 */
void legion_wmi_lighting_sysfs_exit(struct legion_wmi_lighting_priv *priv)
{
	for (int light = 0; light < LEGION_WMI_LIGHTS_COUNT; light++)
		if (priv->groups[light])
			sysfs_remove_group(&priv->fw_attr_kset->kobj,
					   &legion_wmi_lighting_groups[light]);

	kset_unregister(priv->fw_attr_kset);
	device_unregister(priv->fw_attr_dev);
	ida_free(&legion_wmi_lighting_ida, priv->ida_id);
}

/**
 * legion_wmi_lighting_sysfs_init() - Register the firmware attributes
 * @priv: The driver data.
 *
 * The groups of the lights offered (legion_wmi_lighting_offered()).
 *
 * Return: Either 0, or an error code.
 */
int legion_wmi_lighting_sysfs_init(struct legion_wmi_lighting_priv *priv)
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
		if (!legion_wmi_lighting_offered(priv, light))
			continue;

		err = sysfs_create_group(&priv->fw_attr_kset->kobj,
					 &legion_wmi_lighting_groups[light]);
		if (err) {
			legion_wmi_lighting_sysfs_exit(priv);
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
