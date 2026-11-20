/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _I2C_MT65XX_H
#define _I2C_MT65XX_H

struct i2c_adapter;

int mtk_i2c_clock_enable_ex(struct i2c_adapter *adap);
int mtk_i2c_clock_disable_ex(struct i2c_adapter *adap);
int scp_wake_request(struct i2c_adapter *adap);
int scp_wake_release(struct i2c_adapter *adap);

#endif /* _I2C_MT65XX_H */
