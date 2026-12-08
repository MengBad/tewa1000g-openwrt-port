/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * test_gpon.c -- local unit tests for the M3 userspace GPON stack.
 *
 * Builds and runs with no hardware, no root and no network:
 *   make -C tests run
 *
 * Every test drives the state machine purely by feeding it messages.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gpon.h"

static unsigned g_pass, g_fail;

#define CHECK(cond, ...)                                                   \
	do {                                                               \
		if (cond) {                                                \
			g_pass++;                                          \
		} else {                                                   \
			g_fail++;                                          \
			printf("  FAIL %s:%d: ", __func__, __LINE__);      \
			printf(__VA_ARGS__);                               \
			printf("\n");                                       \
		}                                                          \
	} while (0)

#define TEST(name) static void name(void)

static const char *SN_STR = "TCLG1A2B3C4D";

static void make_cfg(struct gpon_cfg *cfg)
{
	gpon_cfg_defaults(cfg);
	gpon_cfg_set_sn(cfg, SN_STR);
}

/* Build a 13-byte downstream PLOAM with a valid CRC into out. */
static void ds_ploam(uint8_t onu_id, uint8_t msg_id, const uint8_t *content,
		     uint8_t out[GPON_PLOAM_LEN])
{
	uint8_t c[GPON_PLOAM_CONTENT_LEN] = { 0 };

	if (content)
		memcpy(c, content, sizeof(c));
	gpon_ploam_build(onu_id, msg_id, c, out);
}

/* Drive a fresh state machine to O2. */
static void bring_to_o2(struct gpon_sm *sm, struct gpon_cfg *cfg)
{
	make_cfg(cfg);
	gpon_sm_init(sm, cfg);
	gpon_sm_feed_psync(sm, 1);
	gpon_sm_feed_lof(sm, 1);	/* no downstream at power-up */
	gpon_sm_feed_lof(sm, 0);	/* the real 1 -> 0 acquisition edge */
}

/* ------------------------------------------------------------------ */

TEST(test_ploam_crc_and_parse)
{
	uint8_t content[GPON_PLOAM_CONTENT_LEN] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
	uint8_t buf[GPON_PLOAM_LEN];
	struct gpon_ploam p;

	CHECK(gpon_ploam_build(0x05, PLOAM_DS_ASSIGN_ONU_ID, content, buf) == GPON_OK,
	      "build failed");
	CHECK(gpon_ploam_parse(buf, sizeof(buf), &p) == GPON_OK, "parse failed");
	CHECK(p.onu_id == 0x05, "onu_id %u", p.onu_id);
	CHECK(p.msg_id == PLOAM_DS_ASSIGN_ONU_ID, "msg_id %u", p.msg_id);
	CHECK(!memcmp(p.content, content, sizeof(content)), "content mismatch");
	CHECK(p.crc_valid, "crc not valid");

	/* A single flipped bit must fail the CRC check. */
	buf[3] ^= 0x40;
	CHECK(gpon_ploam_parse(buf, sizeof(buf), &p) == GPON_E_CRC, "crc should fail");

	/* Wrong length is rejected, not truncated. */
	CHECK(gpon_ploam_parse(buf, 12, &p) == GPON_E_BADLEN, "short frame accepted");
	CHECK(gpon_ploam_parse(buf, 14, &p) == GPON_E_BADLEN, "long frame accepted");
}

TEST(test_o1_to_o2_requires_edge_and_psync)
{
	struct gpon_cfg cfg;
	struct gpon_sm sm;

	make_cfg(&cfg);
	gpon_sm_init(&sm, &cfg);
	CHECK(sm.state == GPON_ST_O1_INITIAL, "init state %s",
	      gpon_state_str(sm.state));

	/* LOF already 0 with no edge: must not advance. */
	CHECK(gpon_sm_feed_lof(&sm, 0) != GPON_OK, "advanced without edge");
	CHECK(sm.state == GPON_ST_O1_INITIAL, "state moved to %s",
	      gpon_state_str(sm.state));

	/* PSync locked but still no 1->0 edge. */
	gpon_sm_feed_psync(&sm, 1);
	CHECK(gpon_sm_feed_lof(&sm, 0) != GPON_OK, "advanced without edge (2)");
	CHECK(sm.state == GPON_ST_O1_INITIAL, "state moved to %s",
	      gpon_state_str(sm.state));

	/* Real 1->0 edge with PSync locked. */
	gpon_sm_feed_lof(&sm, 1);
	CHECK(gpon_sm_feed_lof(&sm, 0) == GPON_OK, "O1->O2 refused");
	CHECK(sm.state == GPON_ST_O2_STANDBY, "state %s", gpon_state_str(sm.state));
	CHECK(sm.transitions == 1, "transitions %u", sm.transitions);
}

TEST(test_o1_to_o2_requires_psync_lock)
{
	struct gpon_cfg cfg;
	struct gpon_sm sm;

	make_cfg(&cfg);
	gpon_sm_init(&sm, &cfg);
	gpon_sm_feed_lof(&sm, 1);
	gpon_sm_feed_psync(&sm, 0);
	CHECK(gpon_sm_feed_lof(&sm, 0) != GPON_OK, "advanced without PSync");
	CHECK(sm.state == GPON_ST_O1_INITIAL, "state %s", gpon_state_str(sm.state));
}

TEST(test_full_ladder_o1_to_o5)
{
	struct gpon_cfg cfg;
	struct gpon_sm sm;
	uint8_t content[GPON_PLOAM_CONTENT_LEN];
	uint8_t msg[GPON_PLOAM_LEN];
	struct gpon_upstream_overhead oh;
	struct gpon_ploam p;

	bring_to_o2(&sm, &cfg);
	CHECK(sm.state == GPON_ST_O2_STANDBY, "state %s", gpon_state_str(sm.state));

	/* O2 -> O3: Upstream_Overhead. */
	memset(content, 0, sizeof(content));
	content[0] = 0x0c;	/* preambles  */
	content[3] = 0x30;	/* burst len  */
	content[4] = 0x2c;	/* guard bits */
	ds_ploam(PLOAM_DS_BCAST_ONU_ID, PLOAM_DS_UPSTREAM_OVERHEAD, content, msg);
	CHECK(gpon_sm_feed_ploam_ds(&sm, msg, sizeof(msg)) == GPON_OK,
	      "Upstream_Overhead refused: %s", sm.last_error);
	CHECK(sm.state == GPON_ST_O3_SERIAL_NUMBER, "state %s",
	      gpon_state_str(sm.state));
	CHECK(sm.overhead_seen, "overhead not recorded");

	gpon_ploam_parse(msg, sizeof(msg), &p);
	CHECK(gpon_ploam_parse_overhead(&p, &oh) == GPON_OK, "overhead parse");
	CHECK(oh.burst_len == 0x30, "burst_len %u", oh.burst_len);
	CHECK(oh.guard_bits == 0x2c, "guard_bits %u", oh.guard_bits);

	/* O3 -> O4: Ranging_Request, EqD computed but not sent. */
	memset(content, 0, sizeof(content));
	content[0] = 0x00;
	content[1] = 0x00;
	content[2] = 0x10;
	content[3] = 0x00;
	ds_ploam(PLOAM_DS_BCAST_ONU_ID, PLOAM_DS_RANGING_TIME, content, msg);
	CHECK(gpon_sm_feed_ploam_ds(&sm, msg, sizeof(msg)) == GPON_OK,
	      "Ranging_Request refused: %s", sm.last_error);
	CHECK(sm.state == GPON_ST_O4_RANGING, "state %s", gpon_state_str(sm.state));
	CHECK(sm.eqd_bits == 4096, "EqD %u", sm.eqd_bits);
	CHECK(sm.us_staged >= 1, "Ranging_Request was not even staged");
	CHECK(sm.us_emitted == 0, "something was emitted");

	/* O4 -> O5: Assign_ONU-ID carrying our serial number. */
	memset(content, 0, sizeof(content));
	content[0] = 0x05;
	memcpy(&content[1], cfg.sn, GPON_SN_LEN);
	ds_ploam(PLOAM_DS_BCAST_ONU_ID, PLOAM_DS_ASSIGN_ONU_ID, content, msg);
	CHECK(gpon_sm_feed_ploam_ds(&sm, msg, sizeof(msg)) == GPON_OK,
	      "Assign_ONU-ID refused: %s", sm.last_error);
	CHECK(sm.state == GPON_ST_O5_OPERATION, "state %s", gpon_state_str(sm.state));
	CHECK(sm.onu_id == 5, "ONU-ID %u", sm.onu_id);
	CHECK(sm.transitions == 4, "transitions %u", sm.transitions);
	CHECK(sm.us_emitted == 0, "us_emitted %u", sm.us_emitted);
}

TEST(test_eqd_computation)
{
	CHECK(gpon_eqd_compute(4096, 0) == 4096, "plain grant");
	CHECK(gpon_eqd_compute(0x10000, 0x4000) == 0xC000, "difference");
	CHECK(gpon_eqd_compute(0, 0x1000) == (0x1FFFFu - 0x0FFFu),
	      "underflow wraps inside the 17-bit field, got %u",
	      gpon_eqd_compute(0, 0x1000));
	CHECK(gpon_eqd_compute(0xFFFFFFFF, 0) == GPON_EQD_MAX_BITS,
	      "high bits not masked off");
}

TEST(test_illegal_transitions_rejected)
{
	struct gpon_cfg cfg;
	struct gpon_sm sm;
	uint8_t content[GPON_PLOAM_CONTENT_LEN];
	uint8_t msg[GPON_PLOAM_LEN];

	/* Ranging_Request in O2 must be refused. */
	bring_to_o2(&sm, &cfg);
	memset(content, 0, sizeof(content));
	ds_ploam(PLOAM_DS_BCAST_ONU_ID, PLOAM_DS_RANGING_TIME, content, msg);
	CHECK(gpon_sm_feed_ploam_ds(&sm, msg, sizeof(msg)) == GPON_E_REJECTED,
	      "Ranging_Request accepted in O2");
	CHECK(sm.state == GPON_ST_O2_STANDBY, "state moved to %s",
	      gpon_state_str(sm.state));

	/* Assign_ONU-ID in O2 must be refused. */
	ds_ploam(PLOAM_DS_BCAST_ONU_ID, PLOAM_DS_ASSIGN_ONU_ID, content, msg);
	CHECK(gpon_sm_feed_ploam_ds(&sm, msg, sizeof(msg)) == GPON_E_REJECTED,
	      "Assign_ONU-ID accepted in O2");
	CHECK(sm.state == GPON_ST_O2_STANDBY, "state moved to %s",
	      gpon_state_str(sm.state));

	/* Upstream_Overhead twice: the second is refused (already O3). */
	ds_ploam(PLOAM_DS_BCAST_ONU_ID, PLOAM_DS_UPSTREAM_OVERHEAD, content, msg);
	CHECK(gpon_sm_feed_ploam_ds(&sm, msg, sizeof(msg)) == GPON_OK,
	      "first overhead");
	CHECK(gpon_sm_feed_ploam_ds(&sm, msg, sizeof(msg)) == GPON_E_REJECTED,
	      "second overhead accepted");
	CHECK(sm.state == GPON_ST_O3_SERIAL_NUMBER, "state %s",
	      gpon_state_str(sm.state));

	/* Deactivate_ONU-ID is illegal in O2. */
	bring_to_o2(&sm, &cfg);
	ds_ploam(PLOAM_DS_BCAST_ONU_ID, PLOAM_DS_DEACTIVATE_ONU_ID, content, msg);
	CHECK(gpon_sm_feed_ploam_ds(&sm, msg, sizeof(msg)) == GPON_E_REJECTED,
	      "Deactivate accepted in O2");

	/* An unknown message id is refused loudly. */
	ds_ploam(PLOAM_DS_BCAST_ONU_ID, 0x7e, content, msg);
	CHECK(gpon_sm_feed_ploam_ds(&sm, msg, sizeof(msg)) == GPON_E_UNKNOWN_MSG,
	      "unknown message id accepted");

	/* A PLOAM addressed to another ONU-ID is refused. */
	ds_ploam(0x11, PLOAM_DS_UPSTREAM_OVERHEAD, content, msg);
	CHECK(gpon_sm_feed_ploam_ds(&sm, msg, sizeof(msg)) == GPON_E_ONUID,
	      "foreign ONU-ID accepted");
}

TEST(test_assign_onu_id_serial_mismatch)
{
	struct gpon_cfg cfg;
	struct gpon_sm sm;
	uint8_t content[GPON_PLOAM_CONTENT_LEN];
	uint8_t msg[GPON_PLOAM_LEN];

	bring_to_o2(&sm, &cfg);
	memset(content, 0, sizeof(content));
	ds_ploam(PLOAM_DS_BCAST_ONU_ID, PLOAM_DS_UPSTREAM_OVERHEAD, content, msg);
	gpon_sm_feed_ploam_ds(&sm, msg, sizeof(msg));
	ds_ploam(PLOAM_DS_BCAST_ONU_ID, PLOAM_DS_RANGING_TIME, content, msg);
	gpon_sm_feed_ploam_ds(&sm, msg, sizeof(msg));
	CHECK(sm.state == GPON_ST_O4_RANGING, "state %s", gpon_state_str(sm.state));

	content[0] = 0x07;
	memset(&content[1], 0xAA, 7);	/* wrong serial */
	ds_ploam(PLOAM_DS_BCAST_ONU_ID, PLOAM_DS_ASSIGN_ONU_ID, content, msg);
	CHECK(gpon_sm_feed_ploam_ds(&sm, msg, sizeof(msg)) == GPON_E_SN_MISMATCH,
	      "wrong serial accepted");
	CHECK(sm.state == GPON_ST_O4_RANGING, "state moved to %s",
	      gpon_state_str(sm.state));
	CHECK(sm.onu_id == GPON_ONU_ID_UNASSIGNED, "ONU-ID assigned anyway");
}

TEST(test_lof_drop_and_deactivate)
{
	struct gpon_cfg cfg;
	struct gpon_sm sm;
	uint8_t content[GPON_PLOAM_CONTENT_LEN] = { 0 };
	uint8_t msg[GPON_PLOAM_LEN];

	bring_to_o2(&sm, &cfg);
	gpon_sm_feed_lof(&sm, 1);
	CHECK(sm.state == GPON_ST_O6_LOS, "state %s", gpon_state_str(sm.state));
	gpon_sm_feed_lof(&sm, 0);
	CHECK(sm.state == GPON_ST_O2_STANDBY, "re-acquire failed: %s",
	      gpon_state_str(sm.state));

	ds_ploam(PLOAM_DS_BCAST_ONU_ID, PLOAM_DS_UPSTREAM_OVERHEAD, content, msg);
	gpon_sm_feed_ploam_ds(&sm, msg, sizeof(msg));
	ds_ploam(PLOAM_DS_BCAST_ONU_ID, PLOAM_DS_DEACTIVATE_ONU_ID, content, msg);
	CHECK(gpon_sm_feed_ploam_ds(&sm, msg, sizeof(msg)) == GPON_OK, "deactivate");
	CHECK(sm.state == GPON_ST_O7_EMERGENCY_STOP, "state %s",
	      gpon_state_str(sm.state));
}

/* ------------------------------------------------------------------ *
 * OMCI
 * ------------------------------------------------------------------ */

static void omci_msg(struct gpon_omci_msg *m, uint8_t type, uint16_t me,
		     uint8_t inst, uint16_t mask)
{
	memset(m, 0, sizeof(*m));
	m->tid = 0x0102;
	m->msg_type = type;
	m->dev_id = 0x000A;
	m->me_class = me;
	m->me_inst = inst;
	m->attr_mask = mask;
}

TEST(test_omci_parse_build_roundtrip)
{
	struct gpon_omci_msg m, back;
	uint8_t buf[GPON_OMCI_MSG_MAX];
	size_t len = 0;

	omci_msg(&m, OMCI_MSG_GET, OMCI_ME_TCONT, 3, 0x8000);
	m.content[0] = 0xEE;
	m.content_len = 1;
	CHECK(gpon_omci_build(&m, buf, sizeof(buf), &len) == GPON_OK, "build");
	CHECK(len == 11, "len %zu", len);
	CHECK(gpon_omci_parse(buf, len, &back) == GPON_OK, "parse");
	CHECK(back.tid == 0x0102, "tid 0x%04x", back.tid);
	CHECK(back.me_class == OMCI_ME_TCONT, "me_class %u", back.me_class);
	CHECK(back.me_inst == 3, "inst %u", back.me_inst);
	CHECK(back.attr_mask == 0x8000, "mask 0x%04x", back.attr_mask);
	CHECK(back.content_len == 1 && back.content[0] == 0xEE, "content");
	CHECK(gpon_omci_parse(buf, 9, &back) == GPON_E_BADLEN,
	      "short header accepted");
}

TEST(test_omci_tcont)
{
	struct gpon_omci_ctx ctx;
	struct gpon_omci_msg req, rsp;
	uint8_t alloc[2] = { 0x03, 0xE8 };	/* 1000 */

	gpon_omci_init(&ctx);
	omci_msg(&req, OMCI_MSG_CREATE, OMCI_ME_TCONT, 1, 0);
	CHECK(gpon_omci_handle(&ctx, &req, &rsp) == GPON_OK, "create T-CONT");
	CHECK(rsp.content[0] == OMCI_RES_SUCCESS, "result 0x%02x", rsp.content[0]);

	CHECK(gpon_omci_mib_set_attr(&ctx, OMCI_ME_TCONT, 1, 0, alloc, 2) == GPON_OK,
	      "set alloc-id");
	omci_msg(&req, OMCI_MSG_GET, OMCI_ME_TCONT, 1, 0x8000);
	CHECK(gpon_omci_handle(&ctx, &req, &rsp) == GPON_OK, "get T-CONT");
	CHECK(rsp.content_len == 2, "content_len %zu", rsp.content_len);
	CHECK(rsp.content[0] == 0x03 && rsp.content[1] == 0xE8, "alloc-id mismatch");

	/* Get on a missing instance is an explicit error, not a silent zero. */
	omci_msg(&req, OMCI_MSG_GET, OMCI_ME_TCONT, 9, 0x8000);
	CHECK(gpon_omci_handle(&ctx, &req, &rsp) != GPON_OK,
	      "missing instance accepted");
	CHECK(rsp.content[0] == OMCI_RES_UNKNOWN_INSTANCE, "result 0x%02x",
	      rsp.content[0]);
}

TEST(test_omci_gem_port)
{
	struct gpon_omci_ctx ctx;
	struct gpon_omci_msg req, rsp;
	uint8_t portid[2] = { 0x04, 0x00 };

	gpon_omci_init(&ctx);
	omci_msg(&req, OMCI_MSG_CREATE, OMCI_ME_GEM_PORT_NETWORK_CTP, 1, 0);
	CHECK(gpon_omci_handle(&ctx, &req, &rsp) == GPON_OK, "create GEM port");
	gpon_omci_mib_set_attr(&ctx, OMCI_ME_GEM_PORT_NETWORK_CTP, 1, 0, portid, 2);

	omci_msg(&req, OMCI_MSG_GET, OMCI_ME_GEM_PORT_NETWORK_CTP, 1, 0x8000);
	CHECK(gpon_omci_handle(&ctx, &req, &rsp) == GPON_OK, "get GEM port");
	CHECK(rsp.content_len == 2, "content_len %zu", rsp.content_len);
	CHECK(rsp.content[0] == 0x04 && rsp.content[1] == 0x00, "gem port id");

	/* Set with the attribute mask pointing at attribute 0. */
	omci_msg(&req, OMCI_MSG_SET, OMCI_ME_GEM_PORT_NETWORK_CTP, 1, 0x8000);
	req.content[0] = 0x55;
	req.content_len = 1;
	CHECK(gpon_omci_handle(&ctx, &req, &rsp) == GPON_OK, "set GEM port");
	CHECK(rsp.content[0] == OMCI_RES_SUCCESS, "set result 0x%02x", rsp.content[0]);
	omci_msg(&req, OMCI_MSG_GET, OMCI_ME_GEM_PORT_NETWORK_CTP, 1, 0x8000);
	gpon_omci_handle(&ctx, &req, &rsp);
	CHECK(rsp.content[0] == 0x55, "attribute not updated: 0x%02x", rsp.content[0]);
}

TEST(test_omci_vlan_tagging_filter)
{
	struct gpon_omci_ctx ctx;
	struct gpon_omci_msg req, rsp;

	gpon_omci_init(&ctx);
	omci_msg(&req, OMCI_MSG_CREATE, OMCI_ME_VLAN_TAGGING_FILTER, 1, 0);
	CHECK(gpon_omci_handle(&ctx, &req, &rsp) == GPON_OK, "create VLAN filter");

	omci_msg(&req, OMCI_MSG_SET, OMCI_ME_VLAN_TAGGING_FILTER, 1, 0x4000);
	req.content[0] = 0x64;	/* vlan 100 */
	req.content_len = 1;
	CHECK(gpon_omci_handle(&ctx, &req, &rsp) == GPON_OK, "set VLAN filter");
	CHECK(rsp.content[0] == OMCI_RES_SUCCESS, "result 0x%02x", rsp.content[0]);

	omci_msg(&req, OMCI_MSG_GET, OMCI_ME_VLAN_TAGGING_FILTER, 1, 0x4000);
	CHECK(gpon_omci_handle(&ctx, &req, &rsp) == GPON_OK, "get VLAN filter");
	CHECK(rsp.content_len == 1 && rsp.content[0] == 0x64, "vlan value");
}

TEST(test_omci_mac_bridge_port_config)
{
	struct gpon_omci_ctx ctx;
	struct gpon_omci_msg req, rsp;
	uint8_t tpid[2] = { 0x81, 0x00 };

	gpon_omci_init(&ctx);
	omci_msg(&req, OMCI_MSG_CREATE, OMCI_ME_MAC_BRIDGE_PORT_CONFIG, 1, 0);
	CHECK(gpon_omci_handle(&ctx, &req, &rsp) == GPON_OK, "create MAC bridge port");
	gpon_omci_mib_set_attr(&ctx, OMCI_ME_MAC_BRIDGE_PORT_CONFIG, 1, 1, tpid, 2);

	omci_msg(&req, OMCI_MSG_GET, OMCI_ME_MAC_BRIDGE_PORT_CONFIG, 1, 0x4000);
	CHECK(gpon_omci_handle(&ctx, &req, &rsp) == GPON_OK, "get MAC bridge port");
	CHECK(rsp.content_len == 2, "content_len %zu", rsp.content_len);
	CHECK(rsp.content[0] == 0x81 && rsp.content[1] == 0x00, "TPID");
}

TEST(test_omci_mib_upload)
{
	struct gpon_omci_ctx ctx;
	struct gpon_omci_msg req, rsp;
	unsigned seq;

	gpon_omci_init(&ctx);
	gpon_omci_mib_add(&ctx, OMCI_ME_ONU_DATA, 0);
	gpon_omci_mib_add(&ctx, OMCI_ME_TCONT, 1);
	gpon_omci_mib_add(&ctx, OMCI_ME_GEM_PORT_NETWORK_CTP, 1);

	omci_msg(&req, OMCI_MSG_MIB_UPLOAD, 0, 0, 0);
	CHECK(gpon_omci_handle(&ctx, &req, &rsp) == GPON_OK, "MIB upload");
	CHECK(rsp.content_len == 28, "upload content_len %zu", rsp.content_len);
	CHECK(rsp.content[0] == 0x00 && rsp.content[1] == OMCI_ME_ONU_DATA,
	      "first entry class 0x%02x%02x", rsp.content[0], rsp.content[1]);

	for (seq = 0; seq < 3; seq++) {
		omci_msg(&req, OMCI_MSG_MIB_UPLOAD_NEXT, 0, 0, 0);
		CHECK(gpon_omci_handle(&ctx, &req, &rsp) == GPON_OK,
		      "upload next %u", seq);
	}
	/* Past the end: an explicit empty success, not garbage. */
	omci_msg(&req, OMCI_MSG_MIB_UPLOAD_NEXT, 0, 0, 0);
	gpon_omci_handle(&ctx, &req, &rsp);
	CHECK(rsp.content_len == 1, "tail content_len %zu", rsp.content_len);
}

TEST(test_omci_get_all_alarms)
{
	struct gpon_omci_ctx ctx;
	struct gpon_omci_msg req, rsp;

	gpon_omci_init(&ctx);
	omci_msg(&req, OMCI_MSG_GET_ALL_ALARMS, 0, 0, 0);
	CHECK(gpon_omci_handle(&ctx, &req, &rsp) == GPON_OK, "get all alarms");
	CHECK(rsp.content_len == 1 && rsp.content[0] == OMCI_RES_SUCCESS,
	      "alarms result 0x%02x", rsp.content[0]);

	omci_msg(&req, OMCI_MSG_GET_ALL_ALARMS_NEXT, 0, 0, 0);
	CHECK(gpon_omci_handle(&ctx, &req, &rsp) == GPON_OK, "get all alarms next");
}

TEST(test_omci_not_implemented_is_loud)
{
	struct gpon_omci_ctx ctx;
	struct gpon_omci_msg req, rsp;

	gpon_omci_init(&ctx);

	/* Known ME class, no handler in this build. */
	omci_msg(&req, OMCI_MSG_GET, OMCI_ME_PRIORITY_QUEUE, 0, 0x8000);
	CHECK(gpon_omci_handle(&ctx, &req, &rsp) == GPON_E_NOT_IMPL,
	      "Priority-Queue silently accepted");
	CHECK(rsp.content[0] == OMCI_RES_NOT_IMPLEMENTED, "result 0x%02x",
	      rsp.content[0]);
	CHECK(strstr(ctx.last_error, "NOT-IMPLEMENTED") != NULL,
	      "no explicit log line: %s", ctx.last_error);
	CHECK(ctx.not_implemented == 1, "counter %u", ctx.not_implemented);

	/* Another known-but-absent ME. */
	omci_msg(&req, OMCI_MSG_SET, OMCI_ME_CIRCUIT_PACK, 0, 0x8000);
	CHECK(gpon_omci_handle(&ctx, &req, &rsp) == GPON_E_NOT_IMPL,
	      "Circuit-Pack silently accepted");
	CHECK(ctx.not_implemented == 2, "counter %u", ctx.not_implemented);

	/* An entirely unknown ME class. */
	omci_msg(&req, OMCI_MSG_GET, 0x9999, 0, 0x8000);
	CHECK(gpon_omci_handle(&ctx, &req, &rsp) == GPON_E_NOT_IMPL,
	      "unknown ME silently accepted");
	CHECK(rsp.content[0] == OMCI_RES_NOT_SUPPORTED, "result 0x%02x",
	      rsp.content[0]);
	CHECK(ctx.not_implemented == 3, "counter %u", ctx.not_implemented);
}

TEST(test_omci_only_accepted_in_o5)
{
	struct gpon_cfg cfg;
	struct gpon_sm sm;
	struct gpon_omci_ctx ctx;
	struct gpon_omci_msg req, rsp;
	uint8_t buf[GPON_OMCI_MSG_MAX];
	size_t len = 0;

	bring_to_o2(&sm, &cfg);
	gpon_omci_init(&ctx);
	omci_msg(&req, OMCI_MSG_GET_ALL_ALARMS, 0, 0, 0);
	gpon_omci_build(&req, buf, sizeof(buf), &len);
	CHECK(gpon_sm_feed_omci_ds(&sm, &ctx, buf, len, &rsp) == GPON_E_REJECTED,
	      "OMCI accepted before O5");
	CHECK(sm.ds_omci_rejected == 1, "rejected counter %u", sm.ds_omci_rejected);
}

/* ------------------------------------------------------------------ *
 * Configuration
 * ------------------------------------------------------------------ */

TEST(test_cfg_defaults_are_rx_only)
{
	struct gpon_cfg cfg;

	gpon_cfg_defaults(&cfg);
	CHECK(cfg.mode == GPON_MODE_RX_ONLY, "default mode is %s",
	      gpon_mode_str(cfg.mode));
	CHECK(cfg.vlan == 0, "default vlan %u", cfg.vlan);
	CHECK(!cfg.sn_valid, "default sn marked valid");
}

TEST(test_cfg_parse_uci)
{
	struct gpon_cfg cfg;
	char err[256] = "";
	const char *text =
		"config gpon 'gpon'\n"
		"\toption sn 'TCLG1A2B3C4D'\n"
		"\toption loid 'loid-1234'\n"
		"\toption password 'secret'\n"
		"\toption vlan '100'\n"
		"\toption mode 'rx_only'\n";

	gpon_cfg_defaults(&cfg);
	CHECK(gpon_cfg_parse_text(&cfg, text, err, sizeof(err)) == GPON_OK,
	      "parse: %s", err);
	CHECK(cfg.sn_valid, "sn not parsed");
	CHECK(!strcmp(cfg.sn_str, "TCLG1A2B3C4D"), "sn_str %s", cfg.sn_str);
	CHECK(cfg.sn[0] == 'T' && cfg.sn[3] == 'G' && cfg.sn[4] == 0x1A &&
	      cfg.sn[5] == 0x2B && cfg.sn[6] == 0x3C && cfg.sn[7] == 0x4D,
	      "sn bytes %02x %02x %02x %02x", cfg.sn[4], cfg.sn[5],
	      cfg.sn[6], cfg.sn[7]);
	CHECK(!strcmp(cfg.loid, "loid-1234"), "loid %s", cfg.loid);
	CHECK(!strcmp(cfg.password, "secret"), "password %s", cfg.password);
	CHECK(cfg.vlan == 100, "vlan %u", cfg.vlan);
	CHECK(cfg.mode == GPON_MODE_RX_ONLY, "mode %s", gpon_mode_str(cfg.mode));
}

TEST(test_cfg_unknown_mode_falls_back_to_rx_only)
{
	struct gpon_cfg cfg;
	char err[256] = "";

	gpon_cfg_defaults(&cfg);
	CHECK(gpon_cfg_parse_text(&cfg, "gpon.mode = transmit\n", err, sizeof(err))
	      == GPON_OK, "parse failed");
	CHECK(cfg.mode == GPON_MODE_RX_ONLY, "unknown mode became %s",
	      gpon_mode_str(cfg.mode));
	CHECK(strstr(err, "forcing rx_only") != NULL, "no warning: %s", err);

	/* 16-hex-digit serial form. */
	gpon_cfg_defaults(&cfg);
	CHECK(gpon_cfg_parse_text(&cfg, "sn = 54434C471A2B3C4D\n", err,
				  sizeof(err)) == GPON_OK, "hex sn parse");
	CHECK(cfg.sn[0] == 0x54 && cfg.sn[1] == 0x43 && cfg.sn[7] == 0x4D,
	      "hex sn bytes");
}

/* ------------------------------------------------------------------ *
 * THE rx_only PROOF: no path in the default configuration can emit.
 * ------------------------------------------------------------------ */

TEST(test_rx_only_lock_is_airtight)
{
	struct gpon_cfg cfg;
	struct gpon_sm sm;
	struct gpon_tx_gate gate;
	struct gpon_pending_up out;
	uint8_t content[GPON_PLOAM_CONTENT_LEN] = { 0 };
	uint8_t msg[GPON_PLOAM_LEN];
	int mode, ack, file;

	/* 1. The compile-time lock is closed in this build. */
	CHECK(GPON_TX_COMPILED_IN == 0, "GPON_ALLOW_TX leaked into the test build");

	/* 2. Lock 1 alone defeats every combination of the other two. */
	for (mode = 0; mode < 2; mode++) {
		for (ack = 0; ack < 2; ack++) {
			for (file = 0; file < 2; file++) {
				gate.mode_tx = mode != 0;
				gate.cli_ack = ack != 0;
				gate.auth_file_present = file != 0;
				CHECK(gpon_tx_gate_eval(&gate) ==
				      GPON_TX_DENIED_COMPILETIME,
				      "gate opened with mode=%d ack=%d file=%d -> %s",
				      mode, ack, file,
				      gpon_tx_verdict_str(gpon_tx_gate_eval(&gate)));
			}
		}
	}

	/* 3. Even a fully forged gate cannot drain the staging queue. */
	bring_to_o2(&sm, &cfg);
	memset(content, 0, sizeof(content));
	ds_ploam(PLOAM_DS_BCAST_ONU_ID, PLOAM_DS_UPSTREAM_OVERHEAD, content, msg);
	gpon_sm_feed_ploam_ds(&sm, msg, sizeof(msg));
	ds_ploam(PLOAM_DS_BCAST_ONU_ID, PLOAM_DS_RANGING_TIME, content, msg);
	gpon_sm_feed_ploam_ds(&sm, msg, sizeof(msg));
	CHECK(sm.us_staged >= 1, "nothing was staged, the test is vacuous");

	gate.mode_tx = 1;
	gate.cli_ack = 1;
	gate.auth_file_present = 1;
	CHECK(gpon_sm_take_pending_up(&sm, &gate, &out) != GPON_OK,
	      "a forged gate drained the queue");
	CHECK(sm.us_emitted == 0, "us_emitted %u", sm.us_emitted);
	CHECK(sm.pending_count >= 1, "queue was drained anyway");
	CHECK(strstr(sm.last_error, "refused") != NULL,
	      "no refusal log line: %s", sm.last_error);

	/* 4. The emit entry point itself refuses. */
	{
		char why[128] = "";

		CHECK(gpon_tx_emit_upstream(msg, why, sizeof(why)) != 0,
		      "gpon_tx_emit_upstream returned success");
		CHECK(strstr(why, "not compiled in") != NULL, "why: %s", why);
	}

	/* 5. A default-configured ONU driven to O5 still emits nothing. */
	{
		struct gpon_cfg dcfg;
		struct gpon_sm dsm;

		gpon_cfg_defaults(&dcfg);
		gpon_cfg_set_sn(&dcfg, SN_STR);
		CHECK(dcfg.mode == GPON_MODE_RX_ONLY, "default mode changed");
		gpon_sm_init(&dsm, &dcfg);
		gpon_sm_feed_psync(&dsm, 1);
		gpon_sm_feed_lof(&dsm, 1);
		gpon_sm_feed_lof(&dsm, 0);
		memset(content, 0, sizeof(content));
		ds_ploam(PLOAM_DS_BCAST_ONU_ID, PLOAM_DS_UPSTREAM_OVERHEAD,
			 content, msg);
		gpon_sm_feed_ploam_ds(&dsm, msg, sizeof(msg));
		ds_ploam(PLOAM_DS_BCAST_ONU_ID, PLOAM_DS_RANGING_TIME, content, msg);
		gpon_sm_feed_ploam_ds(&dsm, msg, sizeof(msg));
		content[0] = 0x01;
		memcpy(&content[1], dcfg.sn, GPON_SN_LEN);
		ds_ploam(PLOAM_DS_BCAST_ONU_ID, PLOAM_DS_ASSIGN_ONU_ID, content, msg);
		gpon_sm_feed_ploam_ds(&dsm, msg, sizeof(msg));
		CHECK(dsm.state == GPON_ST_O5_OPERATION, "not in O5: %s",
		      gpon_state_str(dsm.state));
		CHECK(dsm.us_emitted == 0, "O5 with %u emitted messages",
		      dsm.us_emitted);
		CHECK(dsm.us_staged == 2, "staged %u (expected 2)", dsm.us_staged);
	}
}

/* ------------------------------------------------------------------ *
 * Debugfs text compatibility (the format bcm6856_gpon_rx.c emits)
 * ------------------------------------------------------------------ */

TEST(test_debugfs_text_parsers)
{
	const char *rx_sync =
		"Phase-1.6 RX-only sync monitor (no upstream ever transmitted)\n"
		"  GTC PSync/Superframe: SYNCED (O2+)\n"
		"  RCVR_STATUS=0x00000000  LOF=0 LCDG=0 FEC=0 BIT_ALIGN=3\n"
		"  state: O2-Standby\n";
	const char *rx_sync_nosync =
		"  GTC PSync/Superframe: NOT-SYNCED (O1)\n"
		"  RCVR_STATUS=0x00000001  LOF=1 LCDG=0 FEC=0 BIT_ALIGN=0\n";
	const char *ploamd =
		"RX_PLOAM @0x82db1020 (read-only)\n"
		"  ONU_ID          = 0x05 (5)\n"
		"  ONU_ID_DISABLE  = 0\n";
	int lof = -1, psync = -1, onuid = -1;

	CHECK(gpon_parse_rx_sync_text(rx_sync, &lof, &psync) == GPON_OK,
	      "rx_sync parse");
	CHECK(lof == 0, "lof %d", lof);
	CHECK(psync == 1, "psync %d", psync);

	CHECK(gpon_parse_rx_sync_text(rx_sync_nosync, &lof, &psync) == GPON_OK,
	      "nosync parse");
	CHECK(lof == 1, "lof %d", lof);
	CHECK(psync == 0, "psync %d", psync);

	CHECK(gpon_parse_ploamd_text(ploamd, &onuid) == GPON_OK, "ploamd parse");
	CHECK(onuid == 5, "onu id %d", onuid);

	CHECK(gpon_parse_ploamd_text("nothing here", &onuid) == GPON_E_PARSE,
	      "garbage accepted");
}

/* ------------------------------------------------------------------ *
 * Replay fixtures
 * ------------------------------------------------------------------ */

/*
 * Fixtures are C string literals: hex replay text only, never a .bin file.
 * The same text can be handed to "gpon-ploamd replay <file>" unchanged.
 */

static const char FIX_FULL_LADDER[] =
	"# full_ladder -- O1 -> O2 -> O3 -> O4 -> O5, then OMCI in O5.\n"
	"# A downstream PLOAM frame is 13 hex bytes:\n"
	"#   ONU-ID  Message-ID  content[10]  CRC-8\n"
	"# CRC-8 is poly 0x07, init 0x00, over bytes 0..11.\n"
	"PSYNC 1\n"
	"# No preceding LOF=1 yet: this must be refused.\n"
	"LOF 0\n"
	"EXPECT_ERR\n"
	"EXPECT_STATE O1\n"
	"# A real 1 -> 0 edge with PSync locked: O1 -> O2.\n"
	"LOF 1\n"
	"LOF 0\n"
	"EXPECT_OK\n"
	"EXPECT_STATE O2\n"
	"# Upstream_Overhead (0x01): preambles=0x0c burst=0x30 guard=0x2c.\n"
	"PLOAM ff 01 0c 00 00 30 2c 00 00 00 00 00 14\n"
	"EXPECT_OK\n"
	"EXPECT_STATE O3\n"
	"# Ranging_Request (0x04) with grant = 0x00001000 bits -> EqD 4096.\n"
	"PLOAM ff 04 00 00 10 00 00 00 00 00 00 00 0c\n"
	"EXPECT_OK\n"
	"EXPECT_STATE O4\n"
	"EXPECT_EQD 4096\n"
	"# Assign_ONU-ID (0x03): ONU-ID 5, serial 54 43 4c 47 1a 2b 3c 4d.\n"
	"PLOAM ff 03 05 54 43 4c 47 1a 2b 3c 4d 00 4d\n"
	"EXPECT_OK\n"
	"EXPECT_STATE O5\n"
	"EXPECT_ONUID 5\n"
	"# OMCI Get-All-Alarms in O5 must be accepted.\n"
	"OMCI 00 01 0b 00 0a 00 00 00 00 00\n"
	"EXPECT_OK\n"
	"# Nothing was ever emitted upstream.\n"
	"EXPECT_NO_EMIT\n";

static const char FIX_LOF_REACQUIRE[] =
	"# lof_reacquire -- downstream loss and re-acquisition.\n"
	"PSYNC 1\n"
	"LOF 1\n"
	"LOF 0\n"
	"EXPECT_STATE O2\n"
	"PLOAM ff 01 0c 00 00 30 2c 00 00 00 00 00 14\n"
	"EXPECT_STATE O3\n"
	"# LOF rises while in O3: drop to O6.\n"
	"LOF 1\n"
	"EXPECT_STATE O6\n"
	"# LOF clears with PSync still locked: back to O2.\n"
	"LOF 0\n"
	"EXPECT_STATE O2\n"
	"# The ladder can be climbed again from scratch.\n"
	"PLOAM ff 01 0c 00 00 30 2c 00 00 00 00 00 14\n"
	"EXPECT_STATE O3\n"
	"PLOAM ff 04 00 00 10 00 00 00 00 00 00 00 0c\n"
	"EXPECT_STATE O4\n"
	"EXPECT_EQD 4096\n"
	"PLOAM ff 03 05 54 43 4c 47 1a 2b 3c 4d 00 4d\n"
	"EXPECT_STATE O5\n"
	"EXPECT_NO_EMIT\n";

static const char FIX_OMCI_IN_O5[] =
	"# omci_in_o5 -- OMCI MIB exchange driven purely from text.\n"
	"PSYNC 1\n"
	"LOF 1\n"
	"LOF 0\n"
	"PLOAM ff 01 0c 00 00 30 2c 00 00 00 00 00 14\n"
	"PLOAM ff 04 00 00 10 00 00 00 00 00 00 00 0c\n"
	"PLOAM ff 03 05 54 43 4c 47 1a 2b 3c 4d 00 4d\n"
	"EXPECT_STATE O5\n"
	"# MIB-Reset clears the local MIB.\n"
	"OMCI 00 01 0f 00 0a 00 00 00 00 00\n"
	"EXPECT_OK\n"
	"# Create T-CONT (0x0106) instance 1.\n"
	"OMCI 00 02 04 00 0a 01 06 01 00 00\n"
	"EXPECT_OK\n"
	"# Get T-CONT instance 1 (attribute mask 0x8000).\n"
	"OMCI 00 03 09 00 0a 01 06 01 80 00\n"
	"EXPECT_OK\n"
	"# Create GEM Port Network CTP (0x010c) instance 1.\n"
	"OMCI 00 04 04 00 0a 01 0c 01 00 00\n"
	"EXPECT_OK\n"
	"# Create VLAN Tagging Filter (0x0054) instance 1.\n"
	"OMCI 00 05 04 00 0a 00 54 01 00 00\n"
	"EXPECT_OK\n"
	"# Create MAC Bridge Port Config Data (0x002f) instance 1.\n"
	"OMCI 00 06 04 00 0a 00 2f 01 00 00\n"
	"EXPECT_OK\n"
	"# MIB Upload: the whole local MIB is walked.\n"
	"OMCI 00 07 0d 00 0a 00 00 00 00 00\n"
	"EXPECT_OK\n"
	"# An unimplemented ME class must error, never be dropped silently.\n"
	"OMCI 00 08 09 00 0a 01 15 00 80 00\n"
	"EXPECT_ERR\n"
	"EXPECT_NO_EMIT\n";

/* NEGATIVE fixture: Ranging_Request before Upstream_Overhead must fail. */
static const char FIX_ILLEGAL_RANGING_IN_O2[] =
	"# illegal_ranging_in_o2 -- negative fixture.\n"
	"PSYNC 1\n"
	"LOF 1\n"
	"LOF 0\n"
	"EXPECT_STATE O2\n"
	"PLOAM ff 04 00 00 10 00 00 00 00 00 00 00 0c\n"
	"EXPECT_ERR\n"
	"EXPECT_STATE O2\n"
	"# This assertion is wrong on purpose: it is what makes it fail.\n"
	"EXPECT_STATE O4\n";

static int replay_text(const char *name, const char *text,
		       unsigned *failed_out, enum gpon_state *final_out,
		       unsigned *emitted_out)
{
	struct gpon_cfg cfg;
	struct gpon_sm sm;
	struct gpon_replay_result res;
	int rc;

	make_cfg(&cfg);
	gpon_sm_init(&sm, &cfg);
	rc = gpon_replay_run(&sm, text, &res);

	if (failed_out)
		*failed_out = res.failed;
	if (final_out)
		*final_out = sm.state;
	if (emitted_out)
		*emitted_out = sm.us_emitted;
	if (res.failed)
		printf("  [expected-failure] fixture %s: %s\n", name,
		       res.first_error);
	return rc;
}

TEST(test_replay_fixtures)
{
	static const struct {
		const char *name;
		const char *text;
	} good[] = {
		{ "full_ladder",     FIX_FULL_LADDER },
		{ "lof_reacquire",   FIX_LOF_REACQUIRE },
		{ "omci_in_o5",      FIX_OMCI_IN_O5 },
	};
	unsigned failed = 0, emitted = 0;
	enum gpon_state st;
	size_t i;

	for (i = 0; i < sizeof(good) / sizeof(good[0]); i++) {
		st = GPON_ST_O1_INITIAL;
		failed = 0;
		emitted = 0;
		CHECK(replay_text(good[i].name, good[i].text, &failed, &st,
				  &emitted) == GPON_OK,
		      "%s failed (%u checks)", good[i].name, failed);
		CHECK(emitted == 0, "%s emitted %u upstream messages",
		      good[i].name, emitted);
	}

	/*
	 * The negative fixture must fail for the RIGHT reason: a parse/assert
	 * error, with at least one failing assertion inside it.
	 */
	failed = 0;
	CHECK(replay_text("illegal_ranging_in_o2", FIX_ILLEGAL_RANGING_IN_O2,
			  &failed, &st, &emitted) == GPON_E_PARSE,
	      "the negative fixture should fail with GPON_E_PARSE");
	CHECK(failed >= 1, "the negative fixture reported no failing assertion");
	CHECK(st == GPON_ST_O2_STANDBY, "negative fixture ended in %s",
	      gpon_state_str(st));
}

/* ------------------------------------------------------------------ */

int main(void)
{
	printf("gpon-ploam unit tests\n");
	printf("  GPON_TX_COMPILED_IN = %d (must be 0)\n", GPON_TX_COMPILED_IN);
	printf("  tx auth file        = %s\n", GPON_TX_AUTH_FILE);
	printf("  sn under test       = %s\n\n", SN_STR);

	test_ploam_crc_and_parse();
	test_o1_to_o2_requires_edge_and_psync();
	test_o1_to_o2_requires_psync_lock();
	test_full_ladder_o1_to_o5();
	test_eqd_computation();
	test_illegal_transitions_rejected();
	test_assign_onu_id_serial_mismatch();
	test_lof_drop_and_deactivate();
	test_omci_parse_build_roundtrip();
	test_omci_tcont();
	test_omci_gem_port();
	test_omci_vlan_tagging_filter();
	test_omci_mac_bridge_port_config();
	test_omci_mib_upload();
	test_omci_get_all_alarms();
	test_omci_not_implemented_is_loud();
	test_omci_only_accepted_in_o5();
	test_cfg_defaults_are_rx_only();
	test_cfg_parse_uci();
	test_cfg_unknown_mode_falls_back_to_rx_only();
	test_rx_only_lock_is_airtight();
	test_debugfs_text_parsers();
	test_replay_fixtures();

	printf("\n----------------------------------------\n");
	printf("RESULT: %u passed, %u failed, %u total\n",
	       g_pass, g_fail, g_pass + g_fail);
	if (g_fail) {
		printf("STATUS: FAILED\n");
		return 1;
	}
	printf("STATUS: PASS\n");
	return 0;
}
