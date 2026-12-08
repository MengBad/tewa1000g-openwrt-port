/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * gpon_util.c -- shared strings, the three-lock TX gate, small text helpers,
 *                and the plain-text replay engine.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gpon.h"

const char *gpon_err_str(int err)
{
	switch (err) {
	case GPON_OK:			return "ok";
	case GPON_E_REJECTED:		return "rejected: illegal transition for current state";
	case GPON_E_BADLEN:		return "bad length";
	case GPON_E_CRC:		return "bad CRC";
	case GPON_E_SN_MISMATCH:	return "serial number mismatch";
	case GPON_E_ONUID:		return "invalid ONU-ID";
	case GPON_E_EQD_RANGE:		return "equalisation delay out of range";
	case GPON_E_TX_LOCKED:		return "upstream transmit is locked";
	case GPON_E_UNKNOWN_MSG:	return "unknown message";
	case GPON_E_PARSE:		return "parse error";
	case GPON_E_NOMEM:		return "queue full";
	case GPON_E_NOT_IMPL:		return "not implemented";
	case GPON_E_IO:			return "i/o error";
	default:			return "unknown error";
	}
}

const char *gpon_state_str(enum gpon_state s)
{
	switch (s) {
	case GPON_ST_O1_INITIAL:		return "O1-Initial";
	case GPON_ST_O2_STANDBY:		return "O2-Standby";
	case GPON_ST_O3_SERIAL_NUMBER:		return "O3-SerialNumber";
	case GPON_ST_O4_RANGING:		return "O4-Ranging";
	case GPON_ST_O5_OPERATION:		return "O5-Operation";
	case GPON_ST_O6_LOS:			return "O6-LossOfSignal";
	case GPON_ST_O7_EMERGENCY_STOP:		return "O7-EmergencyStop";
	default:				return "unknown-state";
	}
}

const char *gpon_mode_str(enum gpon_mode m)
{
	return m == GPON_MODE_TX ? "tx" : "rx_only";
}

const char *gpon_tx_verdict_str(enum gpon_tx_verdict v)
{
	switch (v) {
	case GPON_TX_DENIED_COMPILETIME:
		return "DENIED(lock1: GPON_ALLOW_TX not defined, tx path not compiled in)";
	case GPON_TX_DENIED_NO_MODE:
		return "DENIED(lock3a: mode is not tx)";
	case GPON_TX_DENIED_NO_ACK:
		return "DENIED(lock3b: no --tx-ack token)";
	case GPON_TX_DENIED_NO_AUTH_FILE:
		return "DENIED(lock2: " GPON_TX_AUTH_FILE " absent)";
	case GPON_TX_ALLOWED:
		return "ALLOWED(all three locks released)";
	default:
		return "DENIED(unknown)";
	}
}

/*
 * Lock 1 is evaluated first and unconditionally: with GPON_ALLOW_TX
 * undefined this function cannot return GPON_TX_ALLOWED no matter what the
 * caller passes in, so a stray /etc/gpon/tx_authorized file or a hand-typed
 * --tx-ack token can never reach the upstream path.
 */
enum gpon_tx_verdict gpon_tx_gate_eval(const struct gpon_tx_gate *g)
{
	if (!GPON_TX_COMPILED_IN)
		return GPON_TX_DENIED_COMPILETIME;
	if (!g || !g->mode_tx)
		return GPON_TX_DENIED_NO_MODE;
	if (!g->cli_ack)
		return GPON_TX_DENIED_NO_ACK;
	if (!g->auth_file_present)
		return GPON_TX_DENIED_NO_AUTH_FILE;
	return GPON_TX_ALLOWED;
}

int gpon_tx_emit_upstream(const uint8_t *ploam13, char *why, size_t whylen)
{
	(void)ploam13;
#if GPON_TX_COMPILED_IN
	/*
	 * Even a GPON_ALLOW_TX build has no way to make light: this userspace
	 * stack holds no GPON MAC mapping, no /dev node and no laser
	 * accessor.  Handing the frame to the kernel-side driver is an M6
	 * deliverable and does not exist yet, so the call is refused here.
	 */
	if (why && whylen)
		snprintf(why, whylen,
			 "GPON_ALLOW_TX build: no userspace MAC accessor exists (M6 driver hook required)");
	return GPON_E_NOT_IMPL;
#else
	if (why && whylen)
		snprintf(why, whylen,
			 "tx path is not compiled in (GPON_ALLOW_TX undefined)");
	return -ENOSYS;
#endif
}

int gpon_trim(char *s)
{
	size_t n;
	char *p = s;

	if (!s)
		return -1;
	while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
		p++;
	if (p != s)
		memmove(s, p, strlen(p) + 1);
	n = strlen(s);
	while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' ||
		     s[n - 1] == '\r' || s[n - 1] == '\n'))
		s[--n] = '\0';
	return (int)n;
}

static int hexval(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

/* Accepts "03 00 01 .." or "030001.." with optional 0x prefixes. */
int gpon_hex2bin(const char *hex, uint8_t *out, size_t outmax, size_t *outlen)
{
	size_t n = 0;
	int hi = -1;

	if (!hex || !out || !outlen)
		return GPON_E_PARSE;
	for (; *hex; hex++) {
		int v;
		char c = *hex;

		if (c == ' ' || c == '\t' || c == ':' || c == ',' || c == '-')
			continue;
		if (c == '0' && (hex[1] == 'x' || hex[1] == 'X')) {
			hex++;
			continue;
		}
		v = hexval(c);
		if (v < 0)
			return GPON_E_PARSE;
		if (hi < 0) {
			hi = v;
		} else {
			if (n >= outmax)
				return GPON_E_BADLEN;
			out[n++] = (uint8_t)((hi << 4) | v);
			hi = -1;
		}
	}
	if (hi >= 0)
		return GPON_E_PARSE;
	*outlen = n;
	return GPON_OK;
}

/* ------------------------------------------------------------------ *
 * Text replay engine.
 *
 * Fixture grammar (one directive per line, '#' comments, blank lines ok):
 *
 *   LOF 1                  feed the LOF level
 *   PSYNC 1                feed the GTC PSync lock level
 *   PLOAM ff 01 0c ...     13 hex bytes of a downstream PLOAM
 *   OMCI 00 01 09 00 0A ..  OMCI message, hex
 *   EXPECT_STATE O2        assert the resulting state
 *   EXPECT_EQD 1234        assert the computed EqD in bits
 *   EXPECT_ONUID 5         assert the assigned ONU-ID
 *   EXPECT_ERR             assert the last operation returned an error
 *   EXPECT_OK              assert the last operation returned success
 *   EXPECT_NO_EMIT         assert us_emitted is still zero
 *
 * Fixtures are plain text (or C string literals); no .bin files exist.
 * ------------------------------------------------------------------ */

static const struct {
	const char *name;
	enum gpon_state state;
} state_names[] = {
	{ "O1", GPON_ST_O1_INITIAL },
	{ "O2", GPON_ST_O2_STANDBY },
	{ "O3", GPON_ST_O3_SERIAL_NUMBER },
	{ "O4", GPON_ST_O4_RANGING },
	{ "O5", GPON_ST_O5_OPERATION },
	{ "O6", GPON_ST_O6_LOS },
	{ "O7", GPON_ST_O7_EMERGENCY_STOP },
};

static int parse_state(const char *s, enum gpon_state *out)
{
	size_t i;

	for (i = 0; i < sizeof(state_names) / sizeof(state_names[0]); i++) {
		if (!strcmp(s, state_names[i].name) ||
		    !strcmp(s, gpon_state_str(state_names[i].state))) {
			*out = state_names[i].state;
			return GPON_OK;
		}
	}
	return GPON_E_PARSE;
}

static void res_err(struct gpon_replay_result *res, unsigned line,
		    const char *what)
{
	res->failed++;
	if (!res->first_error[0])
		snprintf(res->first_error, sizeof(res->first_error),
			 "line %u: %s", line, what);
}

int gpon_replay_run(struct gpon_sm *sm, const char *text,
		    struct gpon_replay_result *res)
{
	struct gpon_omci_ctx ctx;
	char line[512];
	const char *p = text;
	int last_rc = GPON_OK;

	if (!sm || !text || !res)
		return GPON_E_PARSE;
	memset(res, 0, sizeof(*res));
	gpon_omci_init(&ctx);

	while (*p) {
		const char *nl = strchr(p, '\n');
		size_t len = nl ? (size_t)(nl - p) : strlen(p);
		char *cmd, *arg;

		if (len >= sizeof(line))
			len = sizeof(line) - 1;
		memcpy(line, p, len);
		line[len] = '\0';
		p = nl ? nl + 1 : p + strlen(p);
		res->lines++;

		if (gpon_trim(line) <= 0 || line[0] == '#')
			continue;

		cmd = line;
		arg = strchr(line, ' ');
		if (arg) {
			*arg++ = '\0';
			gpon_trim(arg);
		} else {
			arg = (char *)"";
		}

		if (!strcmp(cmd, "LOF")) {
			last_rc = gpon_sm_feed_lof(sm, atoi(arg));
		} else if (!strcmp(cmd, "PSYNC")) {
			last_rc = gpon_sm_feed_psync(sm, atoi(arg));
		} else if (!strcmp(cmd, "PLOAM")) {
			uint8_t buf[64];
			size_t n = 0;

			if (gpon_hex2bin(arg, buf, sizeof(buf), &n)) {
				res_err(res, res->lines, "bad hex in PLOAM");
				continue;
			}
			last_rc = gpon_sm_feed_ploam_ds(sm, buf, n);
		} else if (!strcmp(cmd, "OMCI")) {
			uint8_t buf[128];
			size_t n = 0;
			struct gpon_omci_msg rsp;

			if (gpon_hex2bin(arg, buf, sizeof(buf), &n)) {
				res_err(res, res->lines, "bad hex in OMCI");
				continue;
			}
			last_rc = gpon_sm_feed_omci_ds(sm, &ctx, buf, n, &rsp);
		} else if (!strcmp(cmd, "EXPECT_STATE")) {
			enum gpon_state want;

			if (parse_state(arg, &want)) {
				res_err(res, res->lines, "bad state name");
				continue;
			}
			if (sm->state != want) {
				char b[128];

				snprintf(b, sizeof(b), "state is %s, expected %s",
					 gpon_state_str(sm->state),
					 gpon_state_str(want));
				res_err(res, res->lines, b);
				continue;
			}
			res->applied++;
		} else if (!strcmp(cmd, "EXPECT_EQD")) {
			uint32_t want = (uint32_t)strtoul(arg, NULL, 0);

			if (sm->eqd_bits != want) {
				char b[128];

				snprintf(b, sizeof(b), "EqD is %u, expected %u",
					 sm->eqd_bits, want);
				res_err(res, res->lines, b);
				continue;
			}
			res->applied++;
		} else if (!strcmp(cmd, "EXPECT_ONUID")) {
			uint32_t want = (uint32_t)strtoul(arg, NULL, 0);

			if (sm->onu_id != want) {
				char b[128];

				snprintf(b, sizeof(b), "ONU-ID is %u, expected %u",
					 sm->onu_id, want);
				res_err(res, res->lines, b);
				continue;
			}
			res->applied++;
		} else if (!strcmp(cmd, "EXPECT_ERR")) {
			if (last_rc == GPON_OK) {
				res_err(res, res->lines,
					"expected an error, got success");
				continue;
			}
			res->applied++;
		} else if (!strcmp(cmd, "EXPECT_OK")) {
			if (last_rc != GPON_OK) {
				char b[128];

				snprintf(b, sizeof(b), "expected success, got %s",
					 gpon_err_str(last_rc));
				res_err(res, res->lines, b);
				continue;
			}
			res->applied++;
		} else if (!strcmp(cmd, "EXPECT_NO_EMIT")) {
			if (sm->us_emitted != 0) {
				res_err(res, res->lines,
					"an upstream message was emitted");
				continue;
			}
			res->applied++;
		} else {
			res_err(res, res->lines, "unknown directive");
		}
	}
	return res->failed ? GPON_E_PARSE : GPON_OK;
}
