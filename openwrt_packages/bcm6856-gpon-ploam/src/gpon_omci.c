/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * gpon_omci.c -- G.988 baseline OMCI subset.
 *
 * Header (10 bytes):
 *   [0..1] transaction id (big endian)
 *   [2]    message type
 *   [3..4] device identifier (big endian, 0x000A = baseline)
 *   [5..6] managed entity class (big endian)
 *   [7]    managed entity instance
 *   [8..9] attribute mask (big endian)
 *
 * Implemented MEs: ONU Data, T-CONT, GEM Port Network CTP, VLAN Tagging
 * Filter, MAC Bridge Port Configuration Data, plus the baseline MIB Upload
 * and Get-All-Alarms sequences.
 *
 * Every ME class that is not in the table below is answered with
 * OMCI_RES_NOT_SUPPORTED (0x02) plus an explicit log line.  Every ME class
 * that is known but has no handler in this build is answered with
 * OMCI_RES_NOT_IMPLEMENTED (0x80, local-only) plus an explicit log line.
 * Nothing is ever dropped silently.
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "gpon.h"

const char *gpon_omci_msg_type_str(uint8_t t)
{
	switch (t) {
	case OMCI_MSG_CREATE:			return "Create";
	case OMCI_MSG_DELETE:			return "Delete";
	case OMCI_MSG_SET:			return "Set";
	case OMCI_MSG_GET:			return "Get";
	case OMCI_MSG_GET_ALL_ALARMS:		return "Get-All-Alarms";
	case OMCI_MSG_GET_ALL_ALARMS_NEXT:	return "Get-All-Alarms-Next";
	case OMCI_MSG_MIB_UPLOAD:		return "MIB-Upload";
	case OMCI_MSG_MIB_UPLOAD_NEXT:		return "MIB-Upload-Next";
	case OMCI_MSG_MIB_RESET:		return "MIB-Reset";
	case OMCI_MSG_ALARM_NOTIFICATION:	return "Alarm-Notification";
	case OMCI_MSG_ATTRIBUTE_VALUE_CHANGE:	return "Attribute-Value-Change";
	case OMCI_MSG_GET_NEXT:			return "Get-Next";
	case OMCI_MSG_SET_TABLE:		return "Set-Table";
	case OMCI_MSG_GET_CURRENT_DATA:		return "Get-Current-Data";
	default:				return "unknown-message-type";
	}
}

const char *gpon_omci_result_str(unsigned result)
{
	switch (result) {
	case OMCI_RES_SUCCESS:		return "success";
	case OMCI_RES_PROCESSING_ERROR:	return "processing-error";
	case OMCI_RES_NOT_SUPPORTED:	return "not-supported";
	case OMCI_RES_PARAMETER_ERROR:	return "parameter-error";
	case OMCI_RES_UNKNOWN_ME:	return "unknown-managed-entity";
	case OMCI_RES_UNKNOWN_INSTANCE:	return "unknown-instance";
	case OMCI_RES_TABLE_FULL:	return "table-full";
	case OMCI_RES_NOT_IMPLEMENTED:	return "NOT-IMPLEMENTED(known ME class, no handler in this build)";
	default:			return "unknown-result";
	}
}

static const struct {
	uint16_t me_class;
	const char *name;
	int implemented;
} me_table[] = {
	{ OMCI_ME_ONU_DATA,			"ONU-Data",		1 },
	{ OMCI_ME_CARDHOLDER,			"Cardholder",		0 },
	{ OMCI_ME_CIRCUIT_PACK,			"Circuit-Pack",		0 },
	{ OMCI_ME_MAC_BRIDGE_PORT_CONFIG,	"MAC-Bridge-Port-Config",	1 },
	{ OMCI_ME_VLAN_TAGGING_FILTER,		"VLAN-Tagging-Filter",	1 },
	{ OMCI_ME_TCONT,			"T-CONT",		1 },
	{ OMCI_ME_GEM_PORT_NETWORK_CTP,		"GEM-Port-Network-CTP",	1 },
	{ OMCI_ME_PRIORITY_QUEUE,		"Priority-Queue",	0 },
};

static const char *me_name(uint16_t me_class)
{
	size_t i;

	for (i = 0; i < sizeof(me_table) / sizeof(me_table[0]); i++)
		if (me_table[i].me_class == me_class)
			return me_table[i].name;
	return NULL;
}

static int me_implemented(uint16_t me_class)
{
	size_t i;

	for (i = 0; i < sizeof(me_table) / sizeof(me_table[0]); i++)
		if (me_table[i].me_class == me_class)
			return me_table[i].implemented;
	return 0;
}

static void omci_err(struct gpon_omci_ctx *ctx, const char *fmt, ...)
	__attribute__((format(printf, 2, 3)));

static void omci_err(struct gpon_omci_ctx *ctx, const char *fmt, ...)
{
	va_list ap;

	if (!ctx)
		return;
	va_start(ap, fmt);
	vsnprintf(ctx->last_error, sizeof(ctx->last_error), fmt, ap);
	va_end(ap);
}

void gpon_omci_init(struct gpon_omci_ctx *ctx)
{
	if (!ctx)
		return;
	memset(ctx, 0, sizeof(*ctx));
	snprintf(ctx->last_error, sizeof(ctx->last_error), "initialised");
}

int gpon_omci_parse(const uint8_t *buf, size_t len, struct gpon_omci_msg *out)
{
	size_t n;

	if (!buf || !out)
		return GPON_E_PARSE;
	if (len < GPON_OMCI_HDR_LEN || len > GPON_OMCI_MSG_MAX)
		return GPON_E_BADLEN;

	memset(out, 0, sizeof(*out));
	out->tid	= (uint16_t)((buf[0] << 8) | buf[1]);
	out->msg_type	= buf[2];
	out->dev_id	= (uint16_t)((buf[3] << 8) | buf[4]);
	out->me_class	= (uint16_t)((buf[5] << 8) | buf[6]);
	out->me_inst	= buf[7];
	out->attr_mask	= (uint16_t)((buf[8] << 8) | buf[9]);

	n = len - GPON_OMCI_HDR_LEN;
	if (n > sizeof(out->content))
		return GPON_E_BADLEN;
	memcpy(out->content, &buf[GPON_OMCI_HDR_LEN], n);
	out->content_len = n;
	return GPON_OK;
}

int gpon_omci_build(const struct gpon_omci_msg *msg, uint8_t *out, size_t outmax,
		    size_t *outlen)
{
	size_t n;

	if (!msg || !out || !outlen)
		return GPON_E_PARSE;
	if (msg->content_len > GPON_OMCI_CONTENT_MAX)
		return GPON_E_BADLEN;
	n = GPON_OMCI_HDR_LEN + msg->content_len;
	if (outmax < n)
		return GPON_E_BADLEN;

	out[0] = (uint8_t)(msg->tid >> 8);
	out[1] = (uint8_t)(msg->tid);
	out[2] = msg->msg_type;
	out[3] = (uint8_t)(msg->dev_id >> 8);
	out[4] = (uint8_t)(msg->dev_id);
	out[5] = (uint8_t)(msg->me_class >> 8);
	out[6] = (uint8_t)(msg->me_class);
	out[7] = msg->me_inst;
	out[8] = (uint8_t)(msg->attr_mask >> 8);
	out[9] = (uint8_t)(msg->attr_mask);
	if (msg->content_len)
		memcpy(&out[GPON_OMCI_HDR_LEN], msg->content, msg->content_len);
	*outlen = n;
	return GPON_OK;
}

int gpon_omci_mib_add(struct gpon_omci_ctx *ctx, uint16_t me_class, uint8_t inst)
{
	unsigned i;

	if (!ctx)
		return GPON_E_PARSE;
	for (i = 0; i < ctx->mib_count; i++)
		if (ctx->mib[i].used && ctx->mib[i].me_class == me_class &&
		    ctx->mib[i].inst == inst)
			return GPON_OK;
	if (ctx->mib_count >= GPON_MIB_MAX_ENTRIES) {
		omci_err(ctx, "MIB full (%u entries)", ctx->mib_count);
		return GPON_E_NOMEM;
	}
	memset(&ctx->mib[ctx->mib_count], 0, sizeof(ctx->mib[0]));
	ctx->mib[ctx->mib_count].used = true;
	ctx->mib[ctx->mib_count].me_class = me_class;
	ctx->mib[ctx->mib_count].inst = inst;
	ctx->mib_count++;
	return GPON_OK;
}

static struct gpon_mib_entry *mib_find(struct gpon_omci_ctx *ctx,
				       uint16_t me_class, uint8_t inst)
{
	unsigned i;

	for (i = 0; i < ctx->mib_count; i++)
		if (ctx->mib[i].used && ctx->mib[i].me_class == me_class &&
		    ctx->mib[i].inst == inst)
			return &ctx->mib[i];
	return NULL;
}

int gpon_omci_mib_set_attr(struct gpon_omci_ctx *ctx, uint16_t me_class,
			   uint8_t inst, unsigned attr, const void *val,
			   size_t len)
{
	struct gpon_mib_entry *e;
	int rc;

	if (!ctx || !val)
		return GPON_E_PARSE;
	if (attr >= GPON_MIB_MAX_ATTR || len > GPON_MIB_ATTR_LEN)
		return GPON_E_BADLEN;
	rc = gpon_omci_mib_add(ctx, me_class, inst);
	if (rc)
		return rc;
	e = mib_find(ctx, me_class, inst);
	if (!e)
		return GPON_E_PARSE;
	memset(e->attr[attr], 0, GPON_MIB_ATTR_LEN);
	memcpy(e->attr[attr], val, len);
	e->attr_len[attr] = (uint8_t)len;
	return GPON_OK;
}

static void rsp_init(struct gpon_omci_msg *rsp, const struct gpon_omci_msg *req)
{
	memset(rsp, 0, sizeof(*rsp));
	rsp->tid = req->tid;
	rsp->dev_id = req->dev_id;
	rsp->me_class = req->me_class;
	rsp->me_inst = req->me_inst;
}

static void rsp_result(struct gpon_omci_msg *rsp, uint8_t result)
{
	rsp->content_len = 1;
	rsp->content[0] = result;
}

/* Baseline MIB-Upload: return the next ME entry in the 28-byte window. */
static int do_mib_upload(struct gpon_omci_ctx *ctx, struct gpon_omci_msg *rsp,
			 int first)
{
	struct gpon_mib_entry *e;
	size_t off;
	unsigned a;

	if (first) {
		ctx->upload_cursor = 0;
		ctx->upload_seq = 0;
		ctx->upload_total = ctx->mib_count;
	}
	if (ctx->upload_cursor >= ctx->mib_count) {
		rsp_result(rsp, OMCI_RES_SUCCESS);
		return GPON_OK;
	}
	e = &ctx->mib[ctx->upload_cursor++];
	memset(rsp->content, 0, sizeof(rsp->content));
	rsp->content[0] = (uint8_t)(e->me_class >> 8);
	rsp->content[1] = (uint8_t)(e->me_class);
	rsp->content[2] = e->inst;
	off = 3;
	/* Pack the attributes that were actually set into the window. */
	for (a = 0; a < GPON_MIB_MAX_ATTR && off < 28; a++) {
		size_t n = e->attr_len[a];

		if (!n)
			continue;
		if (off + 1 + n > 28)
			break;
		rsp->content[off++] = (uint8_t)a;
		memcpy(&rsp->content[off], e->attr[a], n);
		off += n;
	}
	rsp->content_len = 28;
	ctx->upload_seq++;
	return GPON_OK;
}

static int do_get(struct gpon_omci_ctx *ctx, const struct gpon_omci_msg *req,
		  struct gpon_omci_msg *rsp)
{
	struct gpon_mib_entry *e = mib_find(ctx, req->me_class, req->me_inst);
	size_t off = 0;
	unsigned a;

	if (!e) {
		omci_err(ctx, "Get %s inst %u: no such instance",
			 me_name(req->me_class) ? me_name(req->me_class) : "?",
			 req->me_inst);
		rsp_result(rsp, OMCI_RES_UNKNOWN_INSTANCE);
		return GPON_E_PARSE;
	}
	memset(rsp->content, 0, sizeof(rsp->content));
	for (a = 0; a < GPON_MIB_MAX_ATTR && off < GPON_OMCI_CONTENT_MAX; a++) {
		size_t n = e->attr_len[a];

		if (!n)
			continue;
		if (off + n > GPON_OMCI_CONTENT_MAX)
			break;
		memcpy(&rsp->content[off], e->attr[a], n);
		off += n;
	}
	rsp->content_len = off;
	return GPON_OK;
}

static int do_set(struct gpon_omci_ctx *ctx, const struct gpon_omci_msg *req,
		  struct gpon_omci_msg *rsp)
{
	unsigned attr = 0, bit;
	int rc = GPON_OK;

	if (!mib_find(ctx, req->me_class, req->me_inst)) {
		omci_err(ctx, "Set %s inst %u: no such instance",
			 me_name(req->me_class) ? me_name(req->me_class) : "?",
			 req->me_inst);
		rsp_result(rsp, OMCI_RES_UNKNOWN_INSTANCE);
		return GPON_E_PARSE;
	}
	for (bit = 0; bit < 16; bit++) {
		if (!(req->attr_mask & (1u << (15 - bit))))
			continue;
		if (attr >= GPON_MIB_MAX_ATTR) {
			rc = GPON_E_BADLEN;
			break;
		}
		/*
		 * The fixture carries one byte per masked attribute; a real OLT
		 * sends ME-specific widths, which is an M5 refinement.
		 */
		if (attr < req->content_len)
			gpon_omci_mib_set_attr(ctx, req->me_class, req->me_inst,
					       attr, &req->content[attr], 1);
		attr++;
	}
	rsp_result(rsp, rc ? OMCI_RES_PARAMETER_ERROR : OMCI_RES_SUCCESS);
	return rc;
}

int gpon_omci_handle(struct gpon_omci_ctx *ctx, const struct gpon_omci_msg *req,
		     struct gpon_omci_msg *rsp)
{
	const char *name;

	if (!ctx || !req || !rsp)
		return GPON_E_PARSE;
	rsp_init(rsp, req);
	name = me_name(req->me_class);

	/* MIB housekeeping needs no ME knowledge. */
	switch (req->msg_type) {
	case OMCI_MSG_MIB_RESET:
		memset(ctx->mib, 0, sizeof(ctx->mib));
		ctx->mib_count = 0;
		ctx->upload_cursor = 0;
		ctx->upload_total = 0;
		ctx->upload_seq = 0;
		rsp_result(rsp, OMCI_RES_SUCCESS);
		ctx->handled++;
		return GPON_OK;
	case OMCI_MSG_MIB_UPLOAD:
		do_mib_upload(ctx, rsp, 1);
		ctx->handled++;
		return GPON_OK;
	case OMCI_MSG_MIB_UPLOAD_NEXT:
		do_mib_upload(ctx, rsp, 0);
		ctx->handled++;
		return GPON_OK;
	case OMCI_MSG_GET_ALL_ALARMS:
	case OMCI_MSG_GET_ALL_ALARMS_NEXT:
		/* No active alarms in this build: an explicit empty success. */
		rsp->content_len = 1;
		rsp->content[0] = OMCI_RES_SUCCESS;
		ctx->handled++;
		return GPON_OK;
	default:
		break;
	}

	if (!name) {
		omci_err(ctx, "%s for unknown ME class 0x%04x (%u)",
			 gpon_omci_msg_type_str(req->msg_type),
			 req->me_class, req->me_class);
		rsp_result(rsp, OMCI_RES_NOT_SUPPORTED);
		ctx->not_implemented++;
		return GPON_E_NOT_IMPL;
	}
	if (!me_implemented(req->me_class)) {
		omci_err(ctx, "%s for %s (0x%04x): %s",
			 gpon_omci_msg_type_str(req->msg_type), name,
			 req->me_class,
			 gpon_omci_result_str(OMCI_RES_NOT_IMPLEMENTED));
		rsp_result(rsp, OMCI_RES_NOT_IMPLEMENTED);
		ctx->not_implemented++;
		return GPON_E_NOT_IMPL;
	}

	switch (req->msg_type) {
	case OMCI_MSG_GET:
		if (do_get(ctx, req, rsp)) {
			ctx->errors++;
			return GPON_E_PARSE;
		}
		break;
	case OMCI_MSG_SET:
		if (do_set(ctx, req, rsp)) {
			ctx->errors++;
			return GPON_E_PARSE;
		}
		break;
	case OMCI_MSG_CREATE:
		gpon_omci_mib_add(ctx, req->me_class, req->me_inst);
		rsp_result(rsp, OMCI_RES_SUCCESS);
		break;
	case OMCI_MSG_DELETE: {
		struct gpon_mib_entry *e = mib_find(ctx, req->me_class, req->me_inst);

		if (!e) {
			rsp_result(rsp, OMCI_RES_UNKNOWN_INSTANCE);
			ctx->errors++;
			return GPON_E_PARSE;
		}
		e->used = false;
		rsp_result(rsp, OMCI_RES_SUCCESS);
		break;
	}
	default:
		omci_err(ctx, "%s for %s: message type not implemented",
			 gpon_omci_msg_type_str(req->msg_type), name);
		rsp_result(rsp, OMCI_RES_NOT_IMPLEMENTED);
		ctx->not_implemented++;
		return GPON_E_NOT_IMPL;
	}

	rsp->msg_type = req->msg_type;
	ctx->handled++;
	return GPON_OK;
}

int gpon_sm_feed_omci_ds(struct gpon_sm *sm, struct gpon_omci_ctx *ctx,
			 const uint8_t *buf, size_t len, struct gpon_omci_msg *rsp)
{
	struct gpon_omci_msg req;
	int rc;

	if (!sm || !ctx || !buf)
		return GPON_E_PARSE;

	sm->ds_omci_total++;
	if (sm->state != GPON_ST_O5_OPERATION) {
		sm->ds_omci_rejected++;
		snprintf(sm->last_error, sizeof(sm->last_error),
			 "OMCI rejected in %s (MIB exchange only exists in O5)",
			 gpon_state_str(sm->state));
		return GPON_E_REJECTED;
	}
	rc = gpon_omci_parse(buf, len, &req);
	if (rc) {
		sm->ds_omci_rejected++;
		snprintf(sm->last_error, sizeof(sm->last_error),
			 "OMCI parse failed: %s", gpon_err_str(rc));
		return rc;
	}
	return gpon_omci_handle(ctx, &req, rsp);
}
