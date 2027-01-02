// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 *
 * Based on the lenovo-wmi-gamezone driver of the Linux kernel (drivers/platform/x86/lenovo/wmi-gamezone.c),
 * modified and extended for the Lenovo Legion Linux Toolkit:
 *   Copyright (C) 2025 Derek J. Clark <derekjohn.clark@gmail.com>
 */
#include "legion-common.h"
#include "legion-wmi-gamezone.h"
#include "legion-wmi-events.h"
#include "legion-wmi-helpers.h"
#include "legion-wmi-gamezone-sysfs.h"
#include "legion-wmi-other.h"
#include "legion-wmi-fm.h"

#include <linux/acpi.h>
#include <linux/dmi.h>
#include <linux/lockdep.h>
#include <linux/module.h>
#include <linux/types.h>
#include <linux/wmi.h>

#define LEGION_GAMEZONE_GUID "887B54E3-DDDC-4B2C-8B88-68A26A8835D0"

struct quirk_entry {
	bool extreme_supported;
};

static struct quirk_entry quirk_no_extreme_bug = {
	.extreme_supported = false,
};

static const struct dmi_system_id fwbug_list[] = {
	{
		.ident = "Legion Go 8APU1",
		.matches = {
			DMI_MATCH(DMI_SYS_VENDOR, "LENOVO"),
			DMI_MATCH(DMI_PRODUCT_VERSION, "Legion Go 8APU1"),
		},
		.driver_data = &quirk_no_extreme_bug,
	},
	{
		.ident = "Legion Go S 8APU1",
		.matches = {
			DMI_MATCH(DMI_SYS_VENDOR, "LENOVO"),
			DMI_MATCH(DMI_PRODUCT_VERSION, "Legion Go S 8APU1"),
		},
		.driver_data = &quirk_no_extreme_bug,
	},
	{
		.ident = "Legion Go S 8ARP1",
		.matches = {
			DMI_MATCH(DMI_SYS_VENDOR, "LENOVO"),
			DMI_MATCH(DMI_PRODUCT_VERSION, "Legion Go S 8ARP1"),
		},
		.driver_data = &quirk_no_extreme_bug,
	},
	{},

};

static bool
legion_is_ac_connected(const enum power_adapter_status adapter_status)
{
	return adapter_status == LEGION_WMI_GZ_POWER_CHARGE_AC;
}

static enum thermal_mode
legion_current_mode(const struct lenovo_wmi_gz_priv *priv)
{
	if (legion_is_ac_connected(priv->current_adapter_status))
		return priv->current_mode_on_ac;

	return priv->current_mode_on_battery;
}

/*
 * Store the mode of the current power source, gz_mode_lock held
 */
static void legion_store_current_mode(struct lenovo_wmi_gz_priv *priv,
				      const enum thermal_mode mode)
{
	lockdep_assert_held(&priv->gz_mode_lock);

	if (legion_is_ac_connected(priv->current_adapter_status))
		priv->current_mode_on_ac = mode;
	else
		priv->current_mode_on_battery = mode;
}

static void legion_modify_current_mode(struct lenovo_wmi_gz_priv *priv,
				       const enum thermal_mode mode)
{
	guard(spinlock)(&priv->gz_mode_lock);
	legion_store_current_mode(priv, mode);
}

int legion_wmi_gz_get(struct wmi_device *wdev,
		      const enum LEGION_GAMEZONE_METHOD_ID method_id,
		      u32 *value)
{
	return legion_wmi_dev_evaluate_int(wdev, 0x0, method_id, NULL, 0,
					   value);
}

int legion_wmi_gz_set(struct wmi_device *wdev,
		      const enum LEGION_GAMEZONE_METHOD_ID method_id,
		      const u32 value)
{
	struct wmi_method_args_32 args = { value, 0 };

	return legion_wmi_dev_evaluate_int(wdev, 0x0, method_id, (u8 *)&args,
					   sizeof(args), NULL);
}

int legion_wmi_gz_get_string(struct wmi_device *wdev,
			     const enum LEGION_GAMEZONE_METHOD_ID method_id,
			     char *retval, const size_t retval_size)
{
	return legion_wmi_dev_evaluate_string(wdev, 0x0, method_id, NULL, 0,
					      retval, retval_size);
}

/**
 * legion_wmi_gz_call() - Call method for lenovo-wmi-other driver notifier.
 *
 * @nb: The notifier_block registered to lenovo-wmi-other driver.
 * @cmd: The event type.
 *
 *
 * Return: Notifier_block status.
 */
static int legion_wmi_gz_call(struct lenovo_wmi_gz_priv *priv,
			      const unsigned long cmd, void *data)
{
	switch (cmd) {
	case LEGION_WMI_GZ_GET_THERMAL_MODE: {
		enum thermal_mode **mode = data;

		scoped_guard(spinlock, &priv->gz_mode_lock) {
			**mode = legion_current_mode(priv);
		}
	}
		return NOTIFY_OK;
	case LEGION_WMI_GZ_GET_SUPPORTED_THERMAL_MODES: {
		enum thermal_mode **mode = data;

		scoped_guard(spinlock, &priv->gz_mode_lock) {
			(*mode)[0] = LEGION_WMI_GZ_THERMAL_MODE_QUIET;
			(*mode)[1] = LEGION_WMI_GZ_THERMAL_MODE_BALANCED;
			(*mode)[2] = LEGION_WMI_GZ_THERMAL_MODE_PERFORMANCE;
			(*mode)[3] = LEGION_WMI_GZ_THERMAL_MODE_CUSTOM;
			if (priv->extreme_supported) {
				(*mode)[4] = LEGION_WMI_GZ_THERMAL_MODE_EXTREME;
				(*mode)[5] = LEGION_WMI_GZ_THERMAL_MODE_END;
			} else {
				(*mode)[4] = LEGION_WMI_GZ_THERMAL_MODE_END;
			}
		}
	}
		return NOTIFY_OK;
	case LEGION_WMI_GZ_GET_LEGACY_PLATFORM: {
		bool **legacy = data;

		scoped_guard(spinlock, &priv->gz_mode_lock) {
			**legacy = priv->legacy_platform;
		}
	}
		return NOTIFY_OK;
	case LEGION_WMI_GZ_SET_LEGACY_PLATFORM: {
		bool **legacy = data;
		bool changed;

		scoped_guard(spinlock, &priv->gz_mode_lock) {
			changed = priv->legacy_platform != **legacy;
			priv->legacy_platform = **legacy;
		}

		/* Attributes of the older firmware (other mode probed after the sysfs) */
		if (changed && priv->fw_attr_kset)
			legion_wmi_gamezone_sysfs_update(priv);
	}
		return NOTIFY_OK;
	case LEGION_WMI_GZ_GET_SMARTFAN_VERSION: {
		unsigned int **version = data;

		scoped_guard(spinlock, &priv->gz_mode_lock) {
			**version = priv->preloaded_values.IsSupportSmartFan;
		}
	}
		return NOTIFY_OK;

	default:
		return NOTIFY_DONE;
	}
}

static int legion_wmi_other_gz_call(struct notifier_block *nb,
				    const unsigned long cmd, void *data)
{
	return legion_wmi_gz_call(container_of(nb, struct lenovo_wmi_gz_priv,
					       other_nb),
				  cmd, data);
}

static int legion_wmi_fm_gz_call(struct notifier_block *nb,
				 const unsigned long cmd, void *data)
{
	return legion_wmi_gz_call(
		container_of(nb, struct lenovo_wmi_gz_priv, fm_nb), cmd, data);
}

/**
 * legion_wmi_gz_extreme_supported() - Evaluate if a device supports extreme thermal mode.
 * @profile_support_ver: Version of the WMI interface.
 *
 * Determine if the extreme thermal mode is supported by the hardware.
 * Anything version 5 or lower does not. For devices with a version 6 or
 * greater do a DMI check, as some devices report a version that supports
 * extreme mode but have an incomplete entry in the BIOS. To ensure this
 * cannot be set, quirk them to prevent assignment.
 *
 * Return: bool.
 */
static bool
legion_wmi_gz_extreme_supported(const unsigned int profile_support_ver)
{
	if (profile_support_ver < 6)
		return false;

	const struct dmi_system_id *dmi_id = dmi_first_match(fwbug_list);

	if (!dmi_id)
		return true;

	const struct quirk_entry *quirks = dmi_id->driver_data;

	return quirks->extreme_supported;
}

/**
 * legion_wmi_gz_charging_mode_get() - Get the current Charging mode.
 * interface to determine the support level.
 * @wdev: The Gamezone WMI device.
 * @supported: Pointer to return the support level with.
 *
 * Return: 0 on success, or an error code.
 */
static int legion_wmi_gz_charging_mode_get(struct wmi_device *wdev,
					   enum power_adapter_status *mode)
{
	return legion_wmi_gz_get(wdev, GetPowerChargeMode, (u32 *)mode);
}

/**
 * legion_wmi_gz_thermal_mode_get() - Get the thermal mode (smart fan mode) from the firmware.
 * @wdev: The Gamezone WMI device.
 * @mode: Pointer to return the thermal mode with.
 *
 * Return: 0 on success, or an error code.
 */
static int legion_wmi_gz_thermal_mode_get(struct wmi_device *wdev,
					  enum thermal_mode *mode)
{
	u32 value;
	const int ret = legion_wmi_gz_get(wdev, GetSmartFanMode, &value);

	if (ret)
		return ret;

	*mode = value;
	return 0;
}

/* The mode the firmware runs for legion_wmi_gz_owner_set(), @data: driver data */
static int legion_wmi_gz_owner_get_mode(void *data, unsigned int *mode)
{
	enum thermal_mode effective;
	int ret;

	ret = legion_wmi_gz_thermal_mode_effective(data, &effective);
	if (ret)
		return ret;

	*mode = effective;
	return 0;
}

/* The WMI method of legion_wmi_gz_owner_set(), @data: the driver data */
static int legion_wmi_gz_set_smart_fan_mode(void *data, const unsigned int mode)
{
	const struct lenovo_wmi_gz_priv *priv = data;

	return legion_wmi_gz_set(priv->wdev, SetSmartFanMode, mode);
}

/**
 * legion_wmi_gz_thermal_mode_set() - Set the thermal mode (smart fan mode).
 * @priv: Driver data of the Gamezone interface.
 * @mode: The thermal mode.
 *
 * The only way the driver changes the thermal mode (sysfs smart_fan/current_value
 * and platform_profile): the mode is checked against the modes of the notebook
 * (extreme only when supported) and against the owner (/dev/legion-power-mode:
 * another process may write only the mode the firmware runs, nothing is set then),
 * set by WMI, the writer recorded (last_writer) and stored as the mode of the
 * current power source. platform_profile is notified by the WMI event of the
 * firmware that follows the change (not here: the profile store of
 * platform_profile holds its lock while calling profile_set).
 *
 * Return: 0 on success, -EOPNOTSUPP for extreme without support, -EINVAL for an
 * unknown mode, -EBUSY when another process owns the thermal mode, or an error
 * code.
 */
int legion_wmi_gz_thermal_mode_set(struct lenovo_wmi_gz_priv *priv,
				   const enum thermal_mode mode)
{
	int ret;

	switch (mode) {
	case LEGION_WMI_GZ_THERMAL_MODE_QUIET:
	case LEGION_WMI_GZ_THERMAL_MODE_BALANCED:
	case LEGION_WMI_GZ_THERMAL_MODE_PERFORMANCE:
	case LEGION_WMI_GZ_THERMAL_MODE_CUSTOM:
		break;
	case LEGION_WMI_GZ_THERMAL_MODE_EXTREME:
		if (priv->extreme_supported)
			break;
		return -EOPNOTSUPP;
	default:
		return -EINVAL;
	}

	ret = legion_wmi_gz_owner_set(&priv->owner, mode,
				      legion_wmi_gz_owner_get_mode,
				      legion_wmi_gz_set_smart_fan_mode, priv);
	if (ret)
		return ret;

	legion_modify_current_mode(priv, mode);
	return 0;
}

/*
 * Effective thermal mode of the older firmware for its thermal mode event:
 * - the event reports the custom mode as performance (_WED: 3 when CTMD is set),
 * - GetSmartFanMode returns 255 for the active custom mode and for the custom mode kept while it is left on the
 *   battery or a low wattage adapter (CTPA), with the full AC adapter the firmware sets the kept custom mode again
 *   (_Q37, the event may be read before or after it).
 * With the full AC adapter the mode of GetSmartFanMode is the effective mode, otherwise the mode of the event.
 * The power source is read from the firmware too (the events of the power source and of the thermal mode may be
 * handled in any order).
 *
 * WMI methods in the event: only on the older firmware, no lock held; the firmware methods wait for its EC mutex
 * (LFCM) held only shortly by the EC query of the power source.
 *
 * Return: true when the power source was read (status set).
 */
static bool legion_wmi_gz_legacy_mode(struct lenovo_wmi_gz_priv *priv,
				      enum thermal_mode *mode,
				      enum power_adapter_status *status)
{
	enum thermal_mode firmware;

	if (legion_wmi_gz_charging_mode_get(priv->wdev, status))
		return false;

	if (*status != LEGION_WMI_GZ_POWER_CHARGE_AC ||
	    legion_wmi_gz_thermal_mode_get(priv->wdev, &firmware))
		return true;

	switch (firmware) {
	case LEGION_WMI_GZ_THERMAL_MODE_QUIET:
	case LEGION_WMI_GZ_THERMAL_MODE_BALANCED:
	case LEGION_WMI_GZ_THERMAL_MODE_PERFORMANCE:
	case LEGION_WMI_GZ_THERMAL_MODE_CUSTOM:
		*mode = firmware;
		break;
	default:
		break;
	}

	return true;
}

/**
 * legion_wmi_gz_thermal_mode_effective() - The thermal mode the firmware runs now.
 * @priv: Driver data of the Gamezone interface.
 * @mode: Pointer to return the thermal mode with.
 *
 * GetSmartFanMode of the older firmware returns 255 also for the custom mode kept
 * while it is left on the battery or a low wattage adapter (CTPA), the firmware
 * runs the mode of its last thermal mode event then: without the full AC adapter
 * the stored mode of the power source (legion_wmi_gz_legacy_mode()). The newer
 * firmware: its mode.
 *
 * Return: 0 on success, or an error code.
 */
int legion_wmi_gz_thermal_mode_effective(struct lenovo_wmi_gz_priv *priv,
					 enum thermal_mode *mode)
{
	enum power_adapter_status status;
	bool legacy;
	int ret;

	ret = legion_wmi_gz_thermal_mode_get(priv->wdev, mode);
	if (ret)
		return ret;

	scoped_guard(spinlock, &priv->gz_mode_lock) {
		legacy = priv->legacy_platform;
	}

	if (!legacy || *mode != LEGION_WMI_GZ_THERMAL_MODE_CUSTOM ||
	    legion_wmi_gz_charging_mode_get(priv->wdev, &status) ||
	    status == LEGION_WMI_GZ_POWER_CHARGE_AC)
		return 0;

	scoped_guard(spinlock, &priv->gz_mode_lock) {
		priv->current_adapter_status = status;
		*mode = legion_current_mode(priv);
	}

	return 0;
}

/**
 * legion_wmi_gz_event_call() - Call method for lenovo-wmi-events driver notifier.
 * block call chain.
 * @nb: The notifier_block registered to lenovo-wmi-events driver.
 * @cmd: The event type.
 * @data: The data to be updated by the event.
 *
 * For LWMI_EVENT_THERMAL_MODE, set current_mode and notify platform_profile
 * of a change.
 *
 * Return: notifier_block status.
 */
static int legion_wmi_gz_event_call(struct notifier_block *nb,
				    const unsigned long cmd, void *data)
{
	struct lenovo_wmi_gz_priv *priv =
		container_of(nb, struct lenovo_wmi_gz_priv, event_nb);

	switch (cmd) {
	case LEGION_WMI_EVENT_THERMAL_MODE: {
		enum thermal_mode *mode = data;
		const enum thermal_mode reported = *mode;
		enum power_adapter_status status;
		bool status_read = false;
		bool legacy;

		scoped_guard(spinlock, &priv->gz_mode_lock) {
			legacy = priv->legacy_platform;
		}

		/* Older firmware: the effective mode from the firmware (WMI calls, not under the lock) */
		if (legacy)
			status_read = legion_wmi_gz_legacy_mode(priv, mode,
								&status);

		scoped_guard(spinlock, &priv->gz_mode_lock) {
			if (status_read)
				priv->current_adapter_status = status;

			legion_store_current_mode(priv, *mode);
		}

		dev_dbg(&priv->wdev->dev, "thermal mode event %d, effective %d\n",
			reported, *mode);
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 14, 0)
		platform_profile_notify(priv->ppdev);
#else
		platform_profile_notify();
#endif
		return NOTIFY_OK;
	}
	case LEGION_WMI_EVENT_POWER_CHARGE_MODE: {
		/* Just update the adapter status and notify user space.
		 * Do NOT call WMI methods from within event callbacks as this
		 * can cause deadlocks or freezes (the only exception: the thermal
		 * mode event of the older firmware, see legion_wmi_gz_legacy_mode()).
		 * The thermal mode will be applied when user space requests a
		 * profile change.
		 */
		const enum power_adapter_status *status = data;

		scoped_guard(spinlock, &priv->gz_mode_lock) {
			priv->current_adapter_status = *status;
		}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 14, 0)
		platform_profile_notify(priv->ppdev);
#else
		platform_profile_notify();
#endif
		return NOTIFY_OK;
	}
	default:
		return NOTIFY_DONE;
	}
}

/*
 * Thermal modes and platform profiles:
 *   quiet, balanced, performance  - the same profiles,
 *   extreme                       - max-power (kernel 6.19+), otherwise balanced-performance (hidden choice 6.14+),
 *   custom                        - custom (kernel 6.14+), otherwise balanced-performance (shown, not settable).
 */
static int legion_wmi_gz_mode_to_profile(const enum thermal_mode mode,
					 enum platform_profile_option *profile)
{
	switch (mode) {
	case LEGION_WMI_GZ_THERMAL_MODE_QUIET:
		*profile = PLATFORM_PROFILE_QUIET;
		break;
	case LEGION_WMI_GZ_THERMAL_MODE_BALANCED:
		*profile = PLATFORM_PROFILE_BALANCED;
		break;
	case LEGION_WMI_GZ_THERMAL_MODE_PERFORMANCE:
		*profile = PLATFORM_PROFILE_PERFORMANCE;
		break;
	case LEGION_WMI_GZ_THERMAL_MODE_EXTREME:
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 19, 0)
		*profile = PLATFORM_PROFILE_MAX_POWER;
#else
		*profile = PLATFORM_PROFILE_BALANCED_PERFORMANCE;
#endif
		break;
	case LEGION_WMI_GZ_THERMAL_MODE_CUSTOM:
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 14, 0)
		*profile = PLATFORM_PROFILE_CUSTOM;
#else
		*profile = PLATFORM_PROFILE_BALANCED_PERFORMANCE;
#endif
		break;
	default:
		return -EINVAL;
	}

	return 0;
}

static int
legion_wmi_gz_profile_to_mode(const enum platform_profile_option profile,
			      enum thermal_mode *mode)
{
	switch (profile) {
	case PLATFORM_PROFILE_QUIET:
		*mode = LEGION_WMI_GZ_THERMAL_MODE_QUIET;
		break;
	case PLATFORM_PROFILE_BALANCED:
		*mode = LEGION_WMI_GZ_THERMAL_MODE_BALANCED;
		break;
	case PLATFORM_PROFILE_PERFORMANCE:
		*mode = LEGION_WMI_GZ_THERMAL_MODE_PERFORMANCE;
		break;
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 19, 0)
	case PLATFORM_PROFILE_MAX_POWER:
#endif
	case PLATFORM_PROFILE_BALANCED_PERFORMANCE:
		*mode = LEGION_WMI_GZ_THERMAL_MODE_EXTREME;
		break;
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 14, 0)
	case PLATFORM_PROFILE_CUSTOM:
		*mode = LEGION_WMI_GZ_THERMAL_MODE_CUSTOM;
		break;
#endif
	default:
		return -EOPNOTSUPP;
	}

	return 0;
}

/*
 * Current profile: the thermal mode of the firmware (also stored as the mode of the current power source),
 * the stored mode when the firmware can not be read
 */
static int legion_wmi_gz_current_profile(struct lenovo_wmi_gz_priv *priv,
					 enum platform_profile_option *profile)
{
	enum thermal_mode mode;

	if (legion_wmi_gz_thermal_mode_effective(priv, &mode) == 0) {
		legion_modify_current_mode(priv, mode);
	} else {
		scoped_guard(spinlock, &priv->gz_mode_lock)
			mode = legion_current_mode(priv);
	}

	return legion_wmi_gz_mode_to_profile(mode, profile);
}

static int legion_wmi_gz_set_profile(struct lenovo_wmi_gz_priv *priv,
				     const enum platform_profile_option profile)
{
	enum thermal_mode mode;
	const int ret = legion_wmi_gz_profile_to_mode(profile, &mode);

	if (ret)
		return ret;

	return legion_wmi_gz_thermal_mode_set(priv, mode);
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 14, 0)

static int legion_wmi_gz_profile_get(struct device *dev,
				     enum platform_profile_option *profile)
{
	return legion_wmi_gz_current_profile(dev_get_drvdata(dev), profile);
}

static int legion_wmi_gz_profile_set(struct device *dev,
				     enum platform_profile_option profile)
{
	return legion_wmi_gz_set_profile(dev_get_drvdata(dev), profile);
}

/**
 * legion_wmi_gz_platform_profile_probe - Supported platform profiles
 * @drvdata: Driver data for the interface.
 * @choices: Container for enabled platform profiles.
 *
 * Quiet, balanced, performance and custom; extreme as max-power (kernel 6.19+, see legion_wmi_gz_mode_to_profile).
 *
 * Return: 0.
 */
static int legion_wmi_gz_platform_profile_probe(void *drvdata,
						unsigned long *choices)
{
	set_bit(PLATFORM_PROFILE_QUIET, choices);
	set_bit(PLATFORM_PROFILE_BALANCED, choices);
	set_bit(PLATFORM_PROFILE_PERFORMANCE, choices);
	set_bit(PLATFORM_PROFILE_CUSTOM, choices);
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 19, 0)
	if (((const struct lenovo_wmi_gz_priv *)drvdata)->extreme_supported)
		set_bit(PLATFORM_PROFILE_MAX_POWER, choices);
#endif

	return 0;
}

/**
 * legion_wmi_gz_platform_profile_hidden_choices - Hidden platform profiles
 * @drvdata: Driver data for the interface.
 * @choices: Container for hidden platform profiles.
 *
 * Extreme as balanced-performance on kernels without max-power.
 *
 * Return: 0.
 */
static int legion_wmi_gz_platform_profile_hidden_choices(void *drvdata,
							 unsigned long *choices)
{
#if LINUX_VERSION_CODE < KERNEL_VERSION(6, 19, 0)
	const struct lenovo_wmi_gz_priv *priv = drvdata;

	if (priv->extreme_supported)
		set_bit(PLATFORM_PROFILE_BALANCED_PERFORMANCE, choices);
#endif

	return 0;
}

static const struct platform_profile_ops legion_wmi_gz_platform_profile_ops = {
	.probe = legion_wmi_gz_platform_profile_probe,
	.hidden_choices = legion_wmi_gz_platform_profile_hidden_choices,
	.profile_get = legion_wmi_gz_profile_get,
	.profile_set = legion_wmi_gz_profile_set
};

#else

static int legion_wmi_gz_profile_get(struct platform_profile_handler *pprof,
				     enum platform_profile_option *profile)
{
	return legion_wmi_gz_current_profile(
		container_of(pprof, struct lenovo_wmi_gz_priv,
			     platform_profile_handler),
		profile);
}

static int legion_wmi_gz_profile_set(struct platform_profile_handler *pprof,
				     enum platform_profile_option profile)
{
	return legion_wmi_gz_set_profile(container_of(pprof,
						      struct lenovo_wmi_gz_priv,
						      platform_profile_handler),
					 profile);
}

#endif

static int
legion_wmi_read_static_values(struct wmi_device *wdev,
			      struct game_zone_preloaded_method_values *cache)
{
	int ret = 0;

	ret = legion_wmi_dev_evaluate_int(wdev, 0x0, IsSupportSmartFan, NULL, 0,
					  (u32 *)(&cache->IsSupportSmartFan));
	if (ret)
		return ret;

	ret = legion_wmi_dev_evaluate_int(wdev, 0x0, IsSupportGpuOC, NULL, 0,
					  &cache->IsSupportGpuOC);
	ret = legion_wmi_dev_evaluate_int(wdev, 0x0, IsSupportCpuOC, NULL, 0,
					  &cache->IsSupportCpuOC);
	ret = legion_wmi_dev_evaluate_int(wdev, 0x0, IsSupportDisableWinKey,
					  NULL, 0,
					  &cache->IsSupportDisableWinKey);
	ret = legion_wmi_dev_evaluate_int(wdev, 0x0, IsSupportDisableTP, NULL,
					  0, &cache->IsSupportDisableTP);
	ret = legion_wmi_dev_evaluate_int(wdev, 0x0, IsSupportGSync, NULL, 0,
					  &cache->IsSupportGSync);
	ret = legion_wmi_dev_evaluate_int(wdev, 0x0, IsSupportOD, NULL, 0,
					  &cache->IsSupportOD);
	ret = legion_wmi_dev_evaluate_int(wdev, 0x0, IsSupportIGPUMode, NULL, 0,
					  &cache->IsSupportIGPUMode);

	ret = legion_wmi_dev_evaluate_int(wdev, 0x0, GetFanCount, NULL, 0,
					  &cache->GetFanCount);
	ret = legion_wmi_dev_evaluate_int(wdev, 0x0, GetFanMaxSpeed, NULL, 0,
					  &cache->GetFanMaxSpeed);

	return 0;
}

static int legion_wmi_gz_probe(struct wmi_device *wdev, const void *context)
{
	struct lenovo_wmi_gz_priv *priv =
		devm_kzalloc(&wdev->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	priv->preloaded_values.IsSupportCpuOC = -1;
	priv->preloaded_values.IsSupportDisableTP = -1;
	priv->preloaded_values.IsSupportDisableWinKey = -1;
	priv->preloaded_values.IsSupportGSync = -1;
	priv->preloaded_values.IsSupportGpuOC = -1;
	priv->preloaded_values.IsSupportIGPUMode = -1;
	priv->preloaded_values.IsSupportOD = -1;
	priv->preloaded_values.IsSupportSmartFan = -1;
	priv->preloaded_values.GetFanCount = -1;
	priv->preloaded_values.GetFanMaxSpeed = -1;

	priv->wdev = wdev;

	spin_lock_init(&priv->gz_mode_lock);

	/* Before platform_profile and sysfs: they set the thermal mode (the owner) */
	int ret = legion_wmi_gz_owner_init(&priv->owner, &wdev->dev);

	if (ret)
		return ret;

	dev_set_drvdata(&wdev->dev, priv);

	ret = legion_wmi_read_static_values(wdev, &priv->preloaded_values);

	if (ret)
		return ret;

	if (priv->preloaded_values.IsSupportSmartFan < 1)
		return -ENODEV;

	ret = legion_wmi_gz_charging_mode_get(wdev,
					      &priv->current_adapter_status);
	if (ret)
		return ret;

	/*
	 * The thermal mode is not changed on load: the current mode of the firmware for both power sources
	 * (the stored mode of the other source is updated by the next thermal mode event or read)
	 */
	enum thermal_mode mode = DEFAULT_THERMAL_MODE;

	ret = legion_wmi_gz_thermal_mode_get(wdev, &mode);
	if (ret)
		dev_warn(&wdev->dev, "Failed to read the thermal mode: %d\n",
			 ret);

	priv->current_mode_on_ac = mode;
	priv->current_mode_on_battery = mode;

	priv->extreme_supported = legion_wmi_gz_extreme_supported(
		priv->preloaded_values.IsSupportSmartFan);

	/* Preliminary: SmartFan version only, the other mode adds the LegionZone version when it is probed */
	priv->legacy_platform = priv->preloaded_values.IsSupportSmartFan == 4 ||
				priv->preloaded_values.IsSupportSmartFan == 5;

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 14, 0)
	priv->ppdev = devm_platform_profile_register(
		&wdev->dev, "lenovo-wmi-gamezone", priv,
		&legion_wmi_gz_platform_profile_ops);
	if (IS_ERR(priv->ppdev)) {
		dev_err(&wdev->dev, "Failed to register platform profile\n");
		return (int)PTR_ERR(priv->ppdev);
	}
#else
	priv->platform_profile_handler.profile_get = legion_wmi_gz_profile_get;
	priv->platform_profile_handler.profile_set = legion_wmi_gz_profile_set;

	/* Extreme and custom as balanced-performance (kernels before 6.14 have no custom) */
	set_bit(PLATFORM_PROFILE_QUIET, priv->platform_profile_handler.choices);
	set_bit(PLATFORM_PROFILE_BALANCED,
		priv->platform_profile_handler.choices);
	set_bit(PLATFORM_PROFILE_BALANCED_PERFORMANCE,
		priv->platform_profile_handler.choices);
	set_bit(PLATFORM_PROFILE_PERFORMANCE,
		priv->platform_profile_handler.choices);

	ret = platform_profile_register(&priv->platform_profile_handler);
	if (ret)
		return ret;
#endif

	priv->event_nb.notifier_call = legion_wmi_gz_event_call;
	ret = devm_legion_wmi_events_register_notifier(&wdev->dev,
						       &priv->event_nb);
	if (ret)
		goto err_unregister_platform_profile;

	priv->other_nb.notifier_call = legion_wmi_other_gz_call;
	ret = devm_lenovo_wmi_other_register_notifier(&wdev->dev,
						      &priv->other_nb);
	if (ret)
		goto err_unregister_platform_profile;

	priv->fm_nb.notifier_call = legion_wmi_fm_gz_call;
	ret = devm_lenovo_wmi_fm_register_notifier(&wdev->dev, &priv->fm_nb);
	if (ret)
		goto err_unregister_platform_profile;

	ret = legion_wmi_gamezone_sysfs_init(priv);
	if (ret)
		goto err_unregister_platform_profile;

	/* Optional: without the device the thermal mode is only not owned */
	legion_wmi_gz_owner_register(&priv->owner);

	return 0;

err_unregister_platform_profile:
#if LINUX_VERSION_CODE < KERNEL_VERSION(6, 14, 0)
	platform_profile_remove();
#endif
	return ret;
}

static const struct wmi_device_id legion_wmi_gz_id_table[] = {
	{ LEGION_GAMEZONE_GUID, NULL },
	{}
};

static void legion_wmi_gz_remove(struct wmi_device *wdev)
{
	struct lenovo_wmi_gz_priv *priv = dev_get_drvdata(&wdev->dev);

	legion_wmi_gz_owner_unregister(&priv->owner);

	/* Remove sysfs first before devres cleanup */
	legion_wmi_gamezone_sysfs_exit(priv);

#if LINUX_VERSION_CODE < KERNEL_VERSION(6, 14, 0)
	/* Unregister platform profile for older kernels (not devres-managed) */
	platform_profile_remove();
#endif
	/* For kernels >= 6.14.0, platform profile device is automatically cleaned up by devres */
}

static struct wmi_driver lenovo_wmi_gz_driver = {
	.driver = {
		.name = "legion_wmi_gamezone",
		.probe_type = PROBE_FORCE_SYNCHRONOUS,
		/*
		 * No manual unbind: an open /dev/legion-power-mode uses the data
		 * of the device (owner), it keeps the module loaded but not the
		 * device bound
		 */
		.suppress_bind_attrs = true,
	},
	.id_table = legion_wmi_gz_id_table,
	.probe  = legion_wmi_gz_probe,
	.remove = legion_wmi_gz_remove,
	.no_singleton = true,
};

int legion_wmi_gamezone_driver_init(void)
{
	return wmi_driver_register(&lenovo_wmi_gz_driver);
}

void legion_wmi_gamezone_driver_exit(void)
{
	wmi_driver_unregister(&lenovo_wmi_gz_driver);
}

MODULE_DEVICE_TABLE(wmi, legion_wmi_gz_id_table);
