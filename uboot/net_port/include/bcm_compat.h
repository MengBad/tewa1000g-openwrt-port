/* SPDX-License-Identifier: GPL-2.0+ */
/* U-Boot 2019 -> 2027 兼容层 for bcmbca */
#ifndef __BCM_COMPAT_H__
#define __BCM_COMPAT_H__

#include <stdio.h>
#include <linux/errno.h>
#include <linux/string.h>
#include <linux/types.h>
#include <linux/delay.h>
#include <asm/io.h>
#include <asm/global_data.h>
#include <malloc.h>

#ifndef ENOSR
#define ENOSR 63
#endif

/* LED 兼容定义 */
#ifndef __BCM_BCA_LEDCTRL_H
#define __BCM_BCA_LEDCTRL_H
#define LED_SPEED_10    0x00000001
#define LED_SPEED_100   0x00000002
#define LED_SPEED_1G    0x00000004
#define LED_SPEED_2500  0x00000008
#define LED_SPEED_10G   0x00000010
#define LED_SPEED_FAE   (LED_SPEED_10 | LED_SPEED_100)
#define LED_SPEED_GBE   (LED_SPEED_FAE | LED_SPEED_1G)
#define LED_SPEED_ALL   (LED_SPEED_GBE | LED_SPEED_2500 | LED_SPEED_10G)
typedef struct {
    uint32_t port_id;
    uint32_t skip_in_aggregate;
    uint32_t link[4];
    uint32_t activity[4];
} bca_leds_info_t;
#endif

/* dev_* 打印 */
#define dev_err(d, fmt, ...)   printf(fmt, ##__VA_ARGS__)
#define dev_info(d, fmt, ...)  printf(fmt, ##__VA_ARGS__)
#define dev_warn(d, fmt, ...)  printf(fmt, ##__VA_ARGS__)
#define dev_dbg(d, fmt, ...)   do {} while(0)

/* 错误指针 */
#define BCM_IS_ERR(x)   ((unsigned long)(x) >= (unsigned long)-4095)
#define BCM_PTR_ERR(x)  ((long)(uintptr_t)(x))

#endif
