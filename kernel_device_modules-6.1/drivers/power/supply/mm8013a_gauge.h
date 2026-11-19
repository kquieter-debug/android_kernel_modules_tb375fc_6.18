/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _MM8013A_GAUGE_H
#define _MM8013A_GAUGE_H

int mm8013_soc(int *val);
int mm8013_voltage(int *val);
int mm8013_current(int *val);
int mm8013_current_now(int *val);
int mm8013_temperature(int *val);

#endif /* _MM8013A_GAUGE_H */
