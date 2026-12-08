/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * gpon_cfg.c -- UCI package "gpon" configuration.
 *
 *   config gpon 'gpon'
 *       option sn       'TCLG1A2B3C4D'
 *       option loid     'your-loid'
 *       option password 'your-password'
 *       option vlan     '100'
 *       option mode     'rx_only'
 *
 * mode defaults to rx_only, and rx_only is the only value the parser can
 * produce for anything it does not positively recognise: an unknown or
 * misspelled mode stays rx_only rather than falling through to tx.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gpon.h"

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

void gpon_cfg_defaults(struct gpon_cfg *cfg)
{
	if (!cfg)
		return;
	memset(cfg, 0, sizeof(*cfg));
	snprintf(cfg->sn_str, sizeof(cfg->sn_str), "TCLG00000000");
	cfg->sn_valid = false;
	cfg->vlan = 0;
	cfg->mode = GPON_MODE_RX_ONLY;
}

/*
 * Accepts the two forms that show up on real ONTs:
 *   "TCLG1A2B3C4D"      4 ASCII vendor chars + 8 hex digits (12 chars)
 *   "54434C4731A2B3C4D" 16 hex digits
 */
int gpon_cfg_set_sn(struct gpon_cfg *cfg, const char *s)
{
	size_t n, i;
	uint8_t tmp[GPON_SN_LEN];

	if (!cfg || !s)
		return GPON_E_PARSE;
	n = strlen(s);
	if (n != 12 && n != 16)
		return GPON_E_PARSE;

	if (n == 12) {
		memcpy(tmp, s, 4);
		for (i = 0; i < 4; i++) {
			int hi = hexval(s[4 + i * 2]);
			int lo = hexval(s[5 + i * 2]);

			if (hi < 0 || lo < 0)
				return GPON_E_PARSE;
			tmp[4 + i] = (uint8_t)((hi << 4) | lo);
		}
	} else {
		for (i = 0; i < GPON_SN_LEN; i++) {
			int hi = hexval(s[i * 2]);
			int lo = hexval(s[i * 2 + 1]);

			if (hi < 0 || lo < 0)
				return GPON_E_PARSE;
			tmp[i] = (uint8_t)((hi << 4) | lo);
		}
	}

	memcpy(cfg->sn, tmp, GPON_SN_LEN);
	snprintf(cfg->sn_str, sizeof(cfg->sn_str), "%s", s);
	cfg->sn_valid = true;
	return GPON_OK;
}

static void strip_quotes(char *v)
{
	size_t n = strlen(v);

	if (n >= 2 && ((v[0] == '\'' && v[n - 1] == '\'') ||
		       (v[0] == '"' && v[n - 1] == '"'))) {
		memmove(v, v + 1, n - 2);
		v[n - 2] = '\0';
	}
}

static void set_mode(struct gpon_cfg *cfg, const char *v, char *err, size_t errlen)
{
	if (!strcmp(v, "tx")) {
		/*
		 * Parsed, recorded, and still inert: the three-lock gate is
		 * evaluated at every upstream emit, and lock 1 is closed.
		 */
		cfg->mode = GPON_MODE_TX;
		return;
	}
	if (strcmp(v, "rx_only")) {
		if (err && errlen)
			snprintf(err, errlen,
				 "unknown mode '%s', forcing rx_only", v);
	}
	cfg->mode = GPON_MODE_RX_ONLY;
}

int gpon_cfg_parse_text(struct gpon_cfg *cfg, const char *text,
			char *err, size_t errlen)
{
	char line[256];
	const char *p = text;
	unsigned lineno = 0;
	int rc = GPON_OK;

	if (!cfg || !text)
		return GPON_E_PARSE;

	while (*p) {
		const char *nl = strchr(p, '\n');
		size_t len = nl ? (size_t)(nl - p) : strlen(p);
		char *key, *val;

		lineno++;
		if (len >= sizeof(line))
			len = sizeof(line) - 1;
		memcpy(line, p, len);
		line[len] = '\0';
		p = nl ? nl + 1 : p + strlen(p);

		if (gpon_trim(line) <= 0)
			continue;
		if (line[0] == '#')
			continue;

		/*
		 * Two accepted shapes:
		 *   UCI      option sn 'TCLG1A2B3C4D'
		 *   key=val  gpon.sn=TCLG1A2B3C4D
		 */
		key = line;
		if (!strncmp(key, "option", 6) && (key[6] == ' ' || key[6] == '\t')) {
			key += 6;
			gpon_trim(key);
			val = strpbrk(key, " \t");
		} else if (!strncmp(key, "config", 6) &&
			   (key[6] == ' ' || key[6] == '\t')) {
			continue;	/* section header, nothing to assign */
		} else {
			val = strchr(key, '=');
		}
		if (!val)
			continue;
		*val++ = '\0';
		gpon_trim(key);
		gpon_trim(val);
		strip_quotes(val);

		/* UCI hands us "gpon.sn"; the tests use plain "sn". */
		if (!strncmp(key, "gpon.", 5))
			key += 5;
		else if (!strncmp(key, "config.", 7))
			key += 7;

		if (!strcmp(key, "sn")) {
			if (gpon_cfg_set_sn(cfg, val)) {
				if (err && errlen)
					snprintf(err, errlen,
						 "line %u: bad sn '%s' (need 12 or 16 chars)",
						 lineno, val);
				rc = GPON_E_PARSE;
			}
		} else if (!strcmp(key, "loid")) {
			snprintf(cfg->loid, sizeof(cfg->loid), "%s", val);
		} else if (!strcmp(key, "password")) {
			snprintf(cfg->password, sizeof(cfg->password), "%s", val);
		} else if (!strcmp(key, "vlan")) {
			unsigned long v = strtoul(val, NULL, 10);

			if (v > 4094) {
				if (err && errlen)
					snprintf(err, errlen,
						 "line %u: vlan %lu out of range",
						 lineno, v);
				rc = GPON_E_PARSE;
			} else {
				cfg->vlan = (uint16_t)v;
			}
		} else if (!strcmp(key, "mode")) {
			set_mode(cfg, val, err, errlen);
		}
	}
	return rc;
}

int gpon_cfg_parse_file(struct gpon_cfg *cfg, const char *path,
			char *err, size_t errlen)
{
	FILE *f;
	char buf[4096];
	size_t n;
	int rc;

	if (!cfg || !path)
		return GPON_E_PARSE;
	f = fopen(path, "r");
	if (!f) {
		if (err && errlen)
			snprintf(err, errlen, "open %s: %s", path, strerror(errno));
		return GPON_E_IO;
	}
	n = fread(buf, 1, sizeof(buf) - 1, f);
	fclose(f);
	buf[n] = '\0';
	rc = gpon_cfg_parse_text(cfg, buf, err, errlen);
	return rc;
}

void gpon_cfg_dump(const struct gpon_cfg *cfg, char *buf, size_t buflen)
{
	struct gpon_tx_gate gate;

	if (!cfg || !buf || !buflen)
		return;
	memset(&gate, 0, sizeof(gate));
	gate.mode_tx = cfg->mode == GPON_MODE_TX;
	snprintf(buf, buflen,
		 "sn=%s (%s)\n"
		 "loid=%s\n"
		 "password=%s\n"
		 "vlan=%u\n"
		 "mode=%s\n"
		 "tx_path_compiled_in=%d\n"
		 "tx_gate=%s\n",
		 cfg->sn_valid ? cfg->sn_str : "(unset)",
		 cfg->sn_valid ? "valid" : "invalid",
		 cfg->loid[0] ? cfg->loid : "(unset)",
		 cfg->password[0] ? cfg->password : "(unset)",
		 cfg->vlan, gpon_mode_str(cfg->mode),
		 GPON_TX_COMPILED_IN,
		 gpon_tx_verdict_str(gpon_tx_gate_eval(&gate)));
}
