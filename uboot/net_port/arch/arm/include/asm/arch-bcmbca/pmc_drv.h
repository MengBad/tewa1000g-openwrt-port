/* SPDX-License-Identifier: GPL-2.0+ */
/* PMC 驱动占位（U-Boot 构建 BCM6856 用） */
#ifndef __PMC_DRV_H__
#define __PMC_DRV_H__
#include <linux/types.h>
int ReadBPCMRegister(int devAddr, int wordOffset, uint32_t *value);
int WriteBPCMRegister(int devAddr, int wordOffset, uint32_t value);
#endif
