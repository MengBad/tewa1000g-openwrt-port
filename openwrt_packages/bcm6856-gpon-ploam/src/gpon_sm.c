/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * gpon_sm.c -- G.984.3 ONU activation state machine, purely message driven.
 *
 *   O1-Initial        LOF=1, hunting for downstream frame sync
 *      |  LOF 1->0 edge observed AND PSync locked
 *      v
 *   O2-Standby        downstream synced, no upstream yet
 *      |  Upstream_Overhead PLOAM received
 *      v
 *   O3-SerialNumber   ONU-ID unknown, waiting for the ranging window
 *      |  Ranging_Request received -> EqD computed (computed only)
 *      v
 *   O4-Ranging        EqD known, waiting for the identity assignment
 *      |  Assign_ONU-ID received and the serial number matches ours
 *      v
 *   O5-Operation
 *
 * Escape paths: LOF rising from O2..O5 drops to O6-LossOfSignal (which then
 * behaves like O1 and can re-acquire); Deactivate_ONU-ID from O3..O5 drops
 * to O7-EmergencyStop.  Every other message/state pair is rejected with
 * GPON_E_REJECTED and leaves the state untouched.
 *
 * Every function here takes an input and returns a transition.  No file
 * descriptors, no mmap, no ioctl: the unit test drives the whole ladder by
 * feeding buffers.
 */
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gpon.h"

static void set_err(struct gpon_sm *sm, const char *fmt, ...)
	__attribute__((format(printf, 2, 3)));

static void set_err(struct gpon_sm *sm, const char *fmt, ...)
{
	va_list ap;

	if (!sm)
		return;
	va_start(ap, fmt);
	vsnprintf(sm->last_error, sizeof(sm->last_error), fmt, ap);
	va_end(ap);
}

void gpon_sm_init(struct gpon_sm *sm, const struct gpon_cfg *cfg)
{
	if (!sm)
		return;
	memset(sm, 0, sizeof(*sm));
	sm->state = GPON_ST_O1_INITIAL;
	/*
	 * At power-up no downstream level has been observed yet: lof stays
	 * false and lof_seen_high stays false, so the first LOF=0 cannot be
	 * mistaken for a 1->0 acquisition edge.
	 */
	sm->lof = false;
	sm->lof_seen_high = false;
	sm->psync_locked = false;
	sm->onu_id = GPON_ONU_ID_UNASSIGNED;
	sm->eqd_bits = 0;
	sm->cfg = cfg;
	snprintf(sm->last_error, sizeof(sm->last_error), "initialised");
}

static int stage_up(struct gpon_sm *sm, uint8_t msg_id,
		    const uint8_t content[GPON_PLOAM_CONTENT_LEN],
		    const char *reason)
{
	struct gpon_pending_up *p;

	if (sm->pending_count >= GPON_MAX_PENDING_UP) {
		set_err(sm, "upstream staging queue full (%u)", sm->pending_count);
		return GPON_E_NOMEM;
	}
	p = &sm->pending[sm->pending_count++];
	p->msg_id = msg_id;
	if (content)
		memcpy(p->content, content, GPON_PLOAM_CONTENT_LEN);
	else
		memset(p->content, 0, GPON_PLOAM_CONTENT_LEN);
	p->reason = reason;
	sm->us_staged++;
	return GPON_OK;
}

/*
 * Drain one staged upstream message.  This is the only function in the
 * package that can move a message towards the wire, and it is gated by the
 * three-lock verdict.  In the default build the first branch always fires.
 */
int gpon_sm_take_pending_up(struct gpon_sm *sm, const struct gpon_tx_gate *g,
			    struct gpon_pending_up *out)
{
	enum gpon_tx_verdict v;

	if (!sm)
		return GPON_E_PARSE;
	v = gpon_tx_gate_eval(g);
	if (v != GPON_TX_ALLOWED) {
		set_err(sm, "upstream drain refused: %s", gpon_tx_verdict_str(v));
		return -EPERM;
	}
	if (!sm->pending_count)
		return GPON_E_UNKNOWN_MSG;
	if (out)
		*out = sm->pending[0];
	memmove(&sm->pending[0], &sm->pending[1],
		(sm->pending_count - 1) * sizeof(sm->pending[0]));
	sm->pending_count--;
	sm->us_emitted++;
	return GPON_OK;
}

uint32_t gpon_eqd_compute(uint32_t grant_bits, uint32_t local_arrival_bits)
{
	/* (grant - local) mod 2^32, then keep the 17-bit Ranging_Time field. */
	return (uint32_t)((grant_bits - local_arrival_bits) & GPON_EQD_MAX_BITS);
}

int gpon_sm_feed_lof(struct gpon_sm *sm, int lof)
{
	bool now = lof != 0;

	if (!sm)
		return GPON_E_PARSE;

	if (now) {
		sm->lof_seen_high = true;
		if (sm->state >= GPON_ST_O2_STANDBY &&
		    sm->state <= GPON_ST_O5_OPERATION) {
			sm->state = GPON_ST_O6_LOS;
			sm->transitions++;
			sm->onu_id = GPON_ONU_ID_UNASSIGNED;
			sm->eqd_bits = 0;
			sm->sn_announced = false;
			sm->overhead_seen = false;
			sm->ranging_seen = false;
			set_err(sm, "LOF asserted, dropped to %s",
				gpon_state_str(sm->state));
		}
		sm->lof = true;
		return GPON_OK;
	}

	if (!sm->lof) {
		set_err(sm, "LOF already 0, no 1->0 edge (state %s)",
			gpon_state_str(sm->state));
		return GPON_E_REJECTED;
	}

	sm->lof = false;
	if (!sm->lof_seen_high) {
		set_err(sm, "LOF cleared without a preceding 1, no O1->O2 edge");
		return GPON_E_REJECTED;
	}
	if (!sm->psync_locked) {
		set_err(sm, "LOF cleared but PSync is not locked, staying %s",
			gpon_state_str(sm->state));
		return GPON_E_REJECTED;
	}
	if (sm->state == GPON_ST_O1_INITIAL || sm->state == GPON_ST_O6_LOS) {
		sm->state = GPON_ST_O2_STANDBY;
		sm->transitions++;
		set_err(sm, "downstream sync acquired, entered %s",
			gpon_state_str(sm->state));
		return GPON_OK;
	}
	return GPON_E_REJECTED;
}

int gpon_sm_feed_psync(struct gpon_sm *sm, int locked)
{
	if (!sm)
		return GPON_E_PARSE;
	sm->psync_locked = locked != 0;
	return GPON_OK;
}

static int handle_upstream_overhead(struct gpon_sm *sm, const struct gpon_ploam *p)
{
	struct gpon_upstream_overhead oh;

	if (sm->state != GPON_ST_O2_STANDBY) {
		set_err(sm, "Upstream_Overhead rejected in %s",
			gpon_state_str(sm->state));
		return GPON_E_REJECTED;
	}
	if (gpon_ploam_parse_overhead(p, &oh)) {
		set_err(sm, "Upstream_Overhead payload unparseable");
		return GPON_E_PARSE;
	}
	sm->overhead_seen = true;
	sm->state = GPON_ST_O3_SERIAL_NUMBER;
	sm->transitions++;
	set_err(sm, "Upstream_Overhead: burst=%u guard=%u preambles=%u -> %s",
		oh.burst_len, oh.guard_bits, oh.preambles,
		gpon_state_str(sm->state));
	return GPON_OK;
}

static int handle_ranging_request(struct gpon_sm *sm, const struct gpon_ploam *p)
{
	uint32_t grant = ((uint32_t)p->content[0] << 24) |
			 ((uint32_t)p->content[1] << 16) |
			 ((uint32_t)p->content[2] << 8) |
			  (uint32_t)p->content[3];
	uint32_t local = 0;
	uint8_t payload[GPON_PLOAM_CONTENT_LEN];

	if (sm->state != GPON_ST_O3_SERIAL_NUMBER) {
		set_err(sm, "Ranging_Request rejected in %s",
			gpon_state_str(sm->state));
		return GPON_E_REJECTED;
	}
	sm->ranging_seen = true;
	sm->eqd_bits = gpon_eqd_compute(grant, local);

	/* Staged, never emitted: the Ranging_Request we would have sent. */
	memset(payload, 0, sizeof(payload));
	payload[0] = (uint8_t)(sm->eqd_bits >> 24);
	payload[1] = (uint8_t)(sm->eqd_bits >> 16);
	payload[2] = (uint8_t)(sm->eqd_bits >> 8);
	payload[3] = (uint8_t)(sm->eqd_bits);
	stage_up(sm, PLOAM_US_RANGING_REQUEST, payload,
		 "Ranging_Request staged after EqD computation");

	sm->state = GPON_ST_O4_RANGING;
	sm->transitions++;
	set_err(sm, "EqD=%u bits computed (not transmitted) -> %s",
		sm->eqd_bits, gpon_state_str(sm->state));
	return GPON_OK;
}

static int handle_assign_onu_id(struct gpon_sm *sm, const struct gpon_ploam *p)
{
	uint8_t id = p->content[0];
	uint8_t payload[GPON_PLOAM_CONTENT_LEN];

	if (sm->state != GPON_ST_O4_RANGING) {
		set_err(sm, "Assign_ONU-ID rejected in %s",
			gpon_state_str(sm->state));
		return GPON_E_REJECTED;
	}
	if (id > GPON_ONU_ID_MAX) {
		set_err(sm, "Assign_ONU-ID: ONU-ID %u out of range", id);
		return GPON_E_ONUID;
	}
	/*
	 * The serial number must match ours.  A message addressed to another
	 * ONU, or carrying a different serial, is refused and never
	 * half-applied.
	 */
	if (p->onu_id != GPON_ONU_ID_UNASSIGNED && p->onu_id != id) {
		set_err(sm, "Assign_ONU-ID addressed to ONU-ID %u, not us",
			p->onu_id);
		return GPON_E_SN_MISMATCH;
	}
	if (sm->cfg && sm->cfg->sn_valid) {
		/* G.984.3: ONU-ID at content[0], serial number at content[1..8]. */
		if (memcmp(&p->content[1], sm->cfg->sn, GPON_SN_LEN)) {
			set_err(sm, "Assign_ONU-ID serial mismatch");
			return GPON_E_SN_MISMATCH;
		}
	}

	sm->onu_id = id;
	sm->state = GPON_ST_O5_OPERATION;
	sm->transitions++;

	memset(payload, 0, sizeof(payload));
	payload[0] = id;
	stage_up(sm, PLOAM_US_ACKNOWLEDGE, payload,
		 "Acknowledge staged for Assign_ONU-ID");

	set_err(sm, "ONU-ID %u assigned -> %s", id, gpon_state_str(sm->state));
	return GPON_OK;
}

static int handle_deactivate(struct gpon_sm *sm)
{
	if (sm->state < GPON_ST_O3_SERIAL_NUMBER ||
	    sm->state > GPON_ST_O5_OPERATION) {
		set_err(sm, "Deactivate_ONU-ID rejected in %s",
			gpon_state_str(sm->state));
		return GPON_E_REJECTED;
	}
	sm->state = GPON_ST_O7_EMERGENCY_STOP;
	sm->transitions++;
	sm->onu_id = GPON_ONU_ID_UNASSIGNED;
	sm->eqd_bits = 0;
	set_err(sm, "Deactivate_ONU-ID -> %s", gpon_state_str(sm->state));
	return GPON_OK;
}

int gpon_sm_feed_ploam_ds(struct gpon_sm *sm, const uint8_t *buf, size_t len)
{
	struct gpon_ploam p;
	int rc;

	if (!sm || !buf)
		return GPON_E_PARSE;

	sm->ds_ploam_total++;
	rc = gpon_ploam_parse(buf, len, &p);
	if (rc) {
		sm->ds_ploam_rejected++;
		set_err(sm, "PLOAM parse failed: %s", gpon_err_str(rc));
		return rc;
	}

	/*
	 * A message addressed to a specific ONU-ID that is not ours is
	 * dropped.  While our ONU-ID is still unassigned (0xFF) every
	 * specific address counts as "not ours", which is exactly the
	 * O1..O3 behaviour we want.
	 */
	if (p.onu_id != GPON_ONU_ID_UNASSIGNED && p.onu_id != sm->onu_id) {
		sm->ds_ploam_rejected++;
		set_err(sm, "PLOAM for ONU-ID %u, we are %u",
			p.onu_id, sm->onu_id);
		return GPON_E_ONUID;
	}

	switch (p.msg_id) {
	case PLOAM_DS_UPSTREAM_OVERHEAD:
		rc = handle_upstream_overhead(sm, &p);
		break;
	case PLOAM_DS_RANGING_TIME:
		rc = handle_ranging_request(sm, &p);
		break;
	case PLOAM_DS_ASSIGN_ONU_ID:
		rc = handle_assign_onu_id(sm, &p);
		break;
	case PLOAM_DS_DEACTIVATE_ONU_ID:
		rc = handle_deactivate(sm);
		break;
	case PLOAM_DS_SERIAL_NUMBER:
	case PLOAM_DS_DISABLE_SERIAL:
	case PLOAM_DS_REQUEST_PASSWORD:
	case PLOAM_DS_PASSWORD:
	case PLOAM_DS_REQUEST_KEY:
		/* Known, but not required to drive the activation ladder. */
		set_err(sm, "%s noted, no state change",
			gpon_ploam_msg_name(p.msg_id, GPON_PLOAM_DS));
		rc = GPON_OK;
		break;
	default:
		sm->ds_ploam_rejected++;
		set_err(sm, "unknown downstream PLOAM 0x%02x in %s",
			p.msg_id, gpon_state_str(sm->state));
		return GPON_E_UNKNOWN_MSG;
	}

	if (rc == GPON_OK)
		sm->ds_ploam_accepted++;
	else
		sm->ds_ploam_rejected++;
	return rc;
}

/* ------------------------------------------------------------------ *
 * Debugfs text readers (the format bcm6856_gpon_rx.c emits).
 * ------------------------------------------------------------------ */

/*
 * "  GTC PSync/Superframe: SYNCED (O2+)"
 * "  RCVR_STATUS=0x00000001  LOF=1 LCDG=0 FEC=0 BIT_ALIGN=0"
 *
 * LOF comes from the LOF= field; PSync comes from the Superframe line, which
 * the driver prints as "NOT-SYNCED (O1)" or "SYNCED (O2+)".
 */
int gpon_parse_rx_sync_text(const char *text, int *lof, int *psync_locked)
{
	const char *p;
	int saw_lof = 0, saw_sync = 0;

	if (!text)
		return GPON_E_PARSE;
	if (lof)
		*lof = 1;
	if (psync_locked)
		*psync_locked = 0;

	p = strstr(text, "LOF=");
	if (p && lof) {
		*lof = (p[4] == '1');
		saw_lof = 1;
	}
	p = strstr(text, "GTC PSync/Superframe:");
	if (p) {
		p += strlen("GTC PSync/Superframe:");
		while (*p == ' ')
			p++;
		if (psync_locked)
			*psync_locked = !strncmp(p, "SYNCED", 6);
		saw_sync = 1;
	}
	if (!saw_lof && !saw_sync)
		return GPON_E_PARSE;
	return GPON_OK;
}

/* "  ONU_ID          = 0x05 (5)" */
int gpon_parse_ploamd_text(const char *text, int *onu_id)
{
	const char *p;
	char *end;
	unsigned long v;

	if (!text || !onu_id)
		return GPON_E_PARSE;
	p = strstr(text, "ONU_ID ");
	if (!p)
		p = strstr(text, "ONU_ID=");
	if (!p)
		return GPON_E_PARSE;
	p = strchr(p, '=');
	if (!p)
		return GPON_E_PARSE;
	p++;
	while (*p == ' ')
		p++;
	v = strtoul(p, &end, 0);
	if (end == p)
		return GPON_E_PARSE;
	*onu_id = (int)(v & 0xff);
	return GPON_OK;
}
