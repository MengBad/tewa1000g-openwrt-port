# SPDX-License-Identifier: GPL-2.0-only
#
# Host-side unit tests for the M3 PLOAM/OMCI userspace stack.
# No cross toolchain, no root, no hardware, no network.
#
#   make -C tests          build ./test_gpon
#   make -C tests run      build and run the suite
#   make -C tests clean

CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c11 -Wall -Wextra -Wno-unused-parameter -D_DEFAULT_SOURCE
SRC_DIR  = ../src
SRCS     = $(SRC_DIR)/gpon_util.c $(SRC_DIR)/gpon_ploam.c $(SRC_DIR)/gpon_cfg.c \
           $(SRC_DIR)/gpon_sm.c $(SRC_DIR)/gpon_omci.c
# gpon_ploamd.c is deliberately NOT linked: it owns main().
HDRS     = $(SRC_DIR)/gpon.h

all: test_gpon

test_gpon: test_gpon.c $(SRCS) $(HDRS)
	$(CC) $(CFLAGS) -I$(SRC_DIR) -o $@ test_gpon.c $(SRCS)

run: test_gpon
	./test_gpon

clean:
	rm -f test_gpon

.PHONY: all run clean
