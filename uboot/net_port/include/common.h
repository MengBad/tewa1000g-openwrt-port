/* SPDX-License-Identifier: GPL-2.0+ */
/* 兼容垫片：主线 U-Boot 已移除 common.h，为 bcmbca 驱动提供 */
#ifndef __COMMON_H_COMPAT__
#define __COMMON_H_COMPAT__
#include <stdio.h>
#include <linux/string.h>
#include <linux/types.h>
#include <linux/delay.h>
#include <asm/io.h>
#include <asm/global_data.h>
#include <malloc.h>
#include <command.h>
#include <env.h>
#include <net.h>
#include <exports.h>
#endif
