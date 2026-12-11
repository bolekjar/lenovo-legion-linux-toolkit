/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#ifndef LEGION_WMI_LIGHTING_H_
#define LEGION_WMI_LIGHTING_H_

#include <linux/mutex_types.h>
#include <linux/types.h>

struct device;
struct kset;
struct wmi_device;

/*
 * Lights of the firmware, the order of their event types (legion-common.h)
 */
enum legion_wmi_lighting_light {
	LEGION_WMI_LIGHT_LOGO,
	LEGION_WMI_LIGHT_PORTS,
	LEGION_WMI_LIGHT_KEYBOARD,
	LEGION_WMI_LIGHTS_COUNT
};

/**
 * struct legion_wmi_lighting_priv - The driver data of the lighting method
 * @wdev: The WMI device.
 * @fw_attr_dev: The firmware attributes device.
 * @fw_attr_kset: Directory attributes of the device.
 * @mutex: Serializes a write and its read back.
 * @groups: Groups of the lights created.
 * @ida_id: Number of the device.
 */
struct legion_wmi_lighting_priv {
	struct wmi_device *wdev;

	//SysFs
	struct device *fw_attr_dev;
	struct kset *fw_attr_kset;
	struct mutex mutex; /* serializes a write and its read back */
	bool groups[LEGION_WMI_LIGHTS_COUNT];
	int ida_id;
};

int legion_wmi_lighting_get(struct legion_wmi_lighting_priv *priv,
			    enum legion_wmi_lighting_light light,
			    unsigned int *value);
int legion_wmi_lighting_set(struct legion_wmi_lighting_priv *priv,
			    enum legion_wmi_lighting_light light,
			    unsigned int value);
unsigned int legion_wmi_lighting_max(enum legion_wmi_lighting_light light);
bool legion_wmi_lighting_offered(struct legion_wmi_lighting_priv *priv,
				 enum legion_wmi_lighting_light light);

int legion_wmi_lighting_data_driver_init(void);
void legion_wmi_lighting_data_driver_exit(void);
int legion_wmi_lighting_method_driver_init(void);
void legion_wmi_lighting_method_driver_exit(void);

#endif /* LEGION_WMI_LIGHTING_H_ */
