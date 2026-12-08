/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * gpon_ploam.c -- G.984.3 PLOAM framing.
 *
 * Downstream (OLT -> ONU) 13-byte message:
 *   byte 0      ONU-ID      (0xFF = broadcast)
 *   byte 1      Message-ID
 *   bytes 2..11 content (10 bytes)
 *   byte 12     CRC-8 over bytes 0..11, poly x^8+x^2+x+1 (0x07)
 *
 * Nothing here transmits.  gpon_ploam_build() produces a buffer that the
 * caller may inspect or hand to the (locked) staging queue only.
 */
#include <string.h>

#include "gpon.h"

/* CRC-8, poly 0x07, init 0x00, no reflection, no final xor. */
uint8_t gpon_ploam_crc8(const uint8_t *buf, size_t len)
{
	uint8_t crc = 0x00;
	size_t i;
	int b;

	for (i = 0; i < len; i++) {
		crc ^= buf[i];
		for (b = 0; b < 8; b++)
			crc = (uint8_t)((crc & 0x80) ? ((crc << 1) ^ 0x07)
						     : (crc << 1));
	}
	return crc;
}

int gpon_ploam_parse(const uint8_t *buf, size_t len, struct gpon_ploam *out)
{
	uint8_t crc;

	if (!buf || !out)
		return GPON_E_PARSE;
	if (len != GPON_PLOAM_LEN)
		return GPON_E_BADLEN;

	out->onu_id = buf[0];
	out->msg_id = buf[1];
	memcpy(out->content, &buf[2], GPON_PLOAM_CONTENT_LEN);
	out->crc = buf[12];

	crc = gpon_ploam_crc8(buf, GPON_PLOAM_LEN - 1);
	out->crc_valid = (crc == out->crc);
	if (!out->crc_valid)
		return GPON_E_CRC;
	return GPON_OK;
}

int gpon_ploam_build(uint8_t onu_id, uint8_t msg_id,
		     const uint8_t content[GPON_PLOAM_CONTENT_LEN],
		     uint8_t out[GPON_PLOAM_LEN])
{
	if (!out)
		return GPON_E_PARSE;
	out[0] = onu_id;
	out[1] = msg_id;
	if (content)
		memcpy(&out[2], content, GPON_PLOAM_CONTENT_LEN);
	else
		memset(&out[2], 0, GPON_PLOAM_CONTENT_LEN);
	out[12] = gpon_ploam_crc8(out, GPON_PLOAM_LEN - 1);
	return GPON_OK;
}

const char *gpon_ploam_msg_name(uint8_t msg_id, enum gpon_ploam_dir dir)
{
	if (dir == GPON_PLOAM_DS) {
		switch (msg_id) {
		case PLOAM_DS_UPSTREAM_OVERHEAD:	return "Upstream_Overhead";
		case PLOAM_DS_SERIAL_NUMBER:		return "Serial_Number_ONU";
		case PLOAM_DS_ASSIGN_ONU_ID:		return "Assign_ONU-ID";
		case PLOAM_DS_RANGING_TIME:		return "Ranging_Time";
		case PLOAM_DS_DEACTIVATE_ONU_ID:	return "Deactivate_ONU-ID";
		case PLOAM_DS_DISABLE_SERIAL:		return "Disable_Serial_Number";
		case PLOAM_DS_REQUEST_PASSWORD:		return "Request_Password";
		case PLOAM_DS_PASSWORD:			return "Password";
		case PLOAM_DS_REQUEST_KEY:		return "Request_Key";
		case PLOAM_DS_BCAST_ONU_ID:		return "Broadcast";
		default:				return "DS-unknown";
		}
	}
	switch (msg_id) {
	case PLOAM_US_SERIAL_NUMBER:		return "Serial_Number_ONU(US)";
	case PLOAM_US_PASSWORD:			return "Password(US)";
	case PLOAM_US_ACKNOWLEDGE:		return "Acknowledge(US)";
	case PLOAM_US_RANGING_REQUEST:		return "Ranging_Request(US)";
	default:				return "US-unknown";
	}
}

int gpon_ploam_parse_overhead(const struct gpon_ploam *p,
			      struct gpon_upstream_overhead *out)
{
	if (!p || !out)
		return GPON_E_PARSE;
	if (p->msg_id != PLOAM_DS_UPSTREAM_OVERHEAD)
		return GPON_E_UNKNOWN_MSG;

	out->preambles		= p->content[0];
	out->delimiter_len	= p->content[1];
	out->delimiter_val	= p->content[2];
	out->burst_len		= p->content[3];
	out->guard_bits		= p->content[4];
	out->preamble_len	= p->content[5];
	out->preamble1_repeat	= p->content[6];
	out->preamble1_val	= p->content[7];
	out->preamble2_repeat	= p->content[8];
	out->preamble2_val	= p->content[9];
	return GPON_OK;
}
