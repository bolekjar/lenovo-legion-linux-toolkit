/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright Jaroslav Bolek 2026
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */

#ifndef LEGION_WMI_LIGHTING_H_
#define LEGION_WMI_LIGHTING_H_

int legion_wmi_lighting_data_driver_init(void);
void legion_wmi_lighting_data_driver_exit(void);
int legion_wmi_lighting_method_driver_init(void);
void legion_wmi_lighting_method_driver_exit(void);

#endif /* LEGION_WMI_LIGHTING_H_ */
