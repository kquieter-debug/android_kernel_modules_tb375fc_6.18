/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2015 MediaTek Inc.
 */

#ifndef __LC898212XDAF_F__
#define __LC898212XDAF_F__

#include <linux/types.h>

extern int s4AF_WriteReg_LC898212XDAF_F(u8 *a_pSendData, u16 a_sizeSendData,
				     u16 i2cId);
extern int s4AF_ReadReg_LC898212XDAF_F(u8 *a_pSendData, u16 a_sizeSendData,
				    u8 *a_pRecvData, u16 a_sizeRecvData,
				    u16 i2cId);

extern void LC898212XDAF_F_MONO_init(unsigned char Hall_Off,
				     unsigned char Hall_Bias);
extern unsigned char LC898212XDAF_F_MONO_moveAF(short SsSmvEnd);

#endif
