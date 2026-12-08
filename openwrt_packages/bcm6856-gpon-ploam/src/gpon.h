/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * gpon.h -- TEWA-1000G (BCM6856) M3 userspace GPON PLOAM / OMCI stack.
 *
 * Pure userspace.  Nothing in this package opens /dev/mem, a /dev/gpon* node,
 * a serial port, a socket to 192.168.1.1 or starts a TFTP server.  Every
 * state transition is driven by "feed a message in", so the whole stack is
 * unit-testable on a workstation with no hardware attached.
 *
 * DEFAULT MODE IS rx_only AND THE UPSTREAM TRANSMIT PATH IS COMPILED OUT.
 */
#ifndef GPON_H
#define GPON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ------------------------------------------------------------------ *
 * Transmit gate: three independent locks, all must pass.
 * ------------------------------------------------------------------ *
 *
 * Lock 1 (compile time)  GPON_ALLOW_TX is never defined.  This package's
 *                        Makefile has no -DGPON_ALLOW_TX and exposes no
 *                        KCONFIG/menu option that can define it.  When it is
 *                        undefined the upstream emit body is not compiled
 *                        into the binary at all.
 * Lock 2 (runtime file)  /etc/gpon/tx_authorized must exist.  The package
 *                        never creates it, so by default it is absent.
 * Lock 3 (double param)  UCI option mode=tx AND CLI --tx-ack=<token>.
 *                        The only permitted default mode is rx_only, which
 *                        alone keeps lock 3 closed.
 */
#ifdef GPON_ALLOW_TX
#define GPON_TX_COMPILED_IN 1
#else
#define GPON_TX_COMPILED_IN 0
#endif

#define GPON_TX_AUTH_FILE "/etc/gpon/tx_authorized"
#define GPON_TX_ACK_TOKEN "I_ACCEPT_LASER_RISK"

enum gpon_tx_verdict {
	GPON_TX_DENIED_COMPILETIME = 0,	/* lock 1 -- always wins */
	GPON_TX_DENIED_NO_MODE,		/* lock 3a -- mode is not tx */
	GPON_TX_DENIED_NO_ACK,		/* lock 3b -- no CLI --tx-ack */
	GPON_TX_DENIED_NO_AUTH_FILE,	/* lock 2  -- /etc/gpon/tx_authorized */
	GPON_TX_ALLOWED,
};

struct gpon_tx_gate {
	bool mode_tx;		/* UCI option mode == tx */
	bool cli_ack;		/* CLI --tx-ack=I_ACCEPT_LASER_RISK */
	bool auth_file_present;	/* /etc/gpon/tx_authorized exists */
};

const char *gpon_tx_verdict_str(enum gpon_tx_verdict v);
enum gpon_tx_verdict gpon_tx_gate_eval(const struct gpon_tx_gate *g);

/*
 * The one and only upstream emit entry point.  It always links, but its body
 * is guarded by GPON_ALLOW_TX: without the macro it returns -ENOSYS and
 * touches nothing.
 */
int gpon_tx_emit_upstream(const uint8_t *ploam13, char *why, size_t whylen);

/* ------------------------------------------------------------------ *
 * Limits
 * ------------------------------------------------------------------ */
#define GPON_PLOAM_LEN		13
#define GPON_PLOAM_CONTENT_LEN	10
#define GPON_SN_LEN		8
#define GPON_SN_STR_MAX		17
#define GPON_LOID_MAX		24
#define GPON_PASSWORD_MAX	12

#define GPON_OMCI_HDR_LEN	10
#define GPON_OMCI_CONTENT_MAX	34
#define GPON_OMCI_MSG_MAX	(GPON_OMCI_HDR_LEN + GPON_OMCI_CONTENT_MAX)

#define GPON_MIB_MAX_ENTRIES	32
#define GPON_MIB_MAX_ATTR	16
#define GPON_MIB_ATTR_LEN	8

#define GPON_MAX_PENDING_UP	8
#define GPON_EQD_MAX_BITS	0x1FFFFu
#define GPON_ONU_ID_UNASSIGNED	0xFFu
#define GPON_ONU_ID_MAX		253u

/* ------------------------------------------------------------------ *
 * Error codes
 * ------------------------------------------------------------------ */
enum gpon_err {
	GPON_OK = 0,
	GPON_E_REJECTED = -1,	/* illegal transition for the current state */
	GPON_E_BADLEN = -2,
	GPON_E_CRC = -3,
	GPON_E_SN_MISMATCH = -4,
	GPON_E_ONUID = -5,
	GPON_E_EQD_RANGE = -6,
	GPON_E_TX_LOCKED = -7,
	GPON_E_UNKNOWN_MSG = -8,
	GPON_E_PARSE = -9,
	GPON_E_NOMEM = -10,
	GPON_E_NOT_IMPL = -11,
	GPON_E_IO = -12,
};

const char *gpon_err_str(int err);

/* ------------------------------------------------------------------ *
 * Configuration (UCI package "gpon")
 * ------------------------------------------------------------------ */
enum gpon_mode {
	GPON_MODE_RX_ONLY = 0,	/* the only permitted default */
	GPON_MODE_TX = 1,	/* inert without all three locks */
};

struct gpon_cfg {
	char sn_str[GPON_SN_STR_MAX];
	uint8_t sn[GPON_SN_LEN];
	bool sn_valid;
	char loid[GPON_LOID_MAX + 1];
	char password[GPON_PASSWORD_MAX + 1];
	uint16_t vlan;		/* 0 = untagged / not configured */
	enum gpon_mode mode;
};

const char *gpon_mode_str(enum gpon_mode m);
void gpon_cfg_defaults(struct gpon_cfg *cfg);
int gpon_cfg_set_sn(struct gpon_cfg *cfg, const char *s);
int gpon_cfg_parse_text(struct gpon_cfg *cfg, const char *text,
			char *err, size_t errlen);
int gpon_cfg_parse_file(struct gpon_cfg *cfg, const char *path,
			char *err, size_t errlen);
void gpon_cfg_dump(const struct gpon_cfg *cfg, char *buf, size_t buflen);

/* ------------------------------------------------------------------ *
 * PLOAM (G.984.3).  Downstream 13-byte message:
 *   [0] ONU-ID  [1] Message-ID  [2..11] content (10)  [12] CRC-8
 * ------------------------------------------------------------------ */
enum gpon_ploam_dir { GPON_PLOAM_DS = 0, GPON_PLOAM_US = 1 };

struct gpon_ploam {
	uint8_t onu_id;
	uint8_t msg_id;
	uint8_t content[GPON_PLOAM_CONTENT_LEN];
	uint8_t crc;
	bool crc_valid;
};

/* Downstream message IDs consumed by this stack. */
#define PLOAM_DS_UPSTREAM_OVERHEAD	0x01u
#define PLOAM_DS_SERIAL_NUMBER		0x02u
#define PLOAM_DS_ASSIGN_ONU_ID		0x03u
#define PLOAM_DS_RANGING_TIME		0x04u
#define PLOAM_DS_DEACTIVATE_ONU_ID	0x05u
#define PLOAM_DS_DISABLE_SERIAL		0x06u
#define PLOAM_DS_REQUEST_PASSWORD	0x07u
#define PLOAM_DS_PASSWORD		0x08u
#define PLOAM_DS_REQUEST_KEY		0x09u
#define PLOAM_DS_BCAST_ONU_ID		0xFFu

/* Upstream message IDs.  Staged into the pending queue, never emitted. */
#define PLOAM_US_SERIAL_NUMBER		0x01u
#define PLOAM_US_PASSWORD		0x02u
#define PLOAM_US_ACKNOWLEDGE		0x03u
#define PLOAM_US_RANGING_REQUEST	0x04u

uint8_t gpon_ploam_crc8(const uint8_t *buf, size_t len);
int gpon_ploam_parse(const uint8_t *buf, size_t len, struct gpon_ploam *out);
int gpon_ploam_build(uint8_t onu_id, uint8_t msg_id,
		     const uint8_t content[GPON_PLOAM_CONTENT_LEN],
		     uint8_t out[GPON_PLOAM_LEN]);
const char *gpon_ploam_msg_name(uint8_t msg_id, enum gpon_ploam_dir dir);

struct gpon_upstream_overhead {
	uint8_t preambles;
	uint8_t delimiter_len;
	uint8_t delimiter_val;
	uint8_t burst_len;
	uint8_t guard_bits;
	uint8_t preamble_len;
	uint8_t preamble1_repeat;
	uint8_t preamble1_val;
	uint8_t preamble2_repeat;
	uint8_t preamble2_val;
};

int gpon_ploam_parse_overhead(const struct gpon_ploam *p,
			      struct gpon_upstream_overhead *out);

/* ------------------------------------------------------------------ *
 * State machine (G.984.3 activation): O1 -> O2 -> O3 -> O4 -> O5
 * ------------------------------------------------------------------ */
enum gpon_state {
	GPON_ST_O1_INITIAL = 1,
	GPON_ST_O2_STANDBY,
	GPON_ST_O3_SERIAL_NUMBER,
	GPON_ST_O4_RANGING,
	GPON_ST_O5_OPERATION,
	GPON_ST_O6_LOS,			/* lost downstream sync while running */
	GPON_ST_O7_EMERGENCY_STOP,	/* OLT Deactivate_ONU-ID */
};

const char *gpon_state_str(enum gpon_state s);

struct gpon_pending_up {
	uint8_t msg_id;
	uint8_t content[GPON_PLOAM_CONTENT_LEN];
	const char *reason;
};

struct gpon_sm {
	enum gpon_state state;

	/* downstream sync inputs */
	bool lof;		/* current LOF level, true = loss of frame */
	bool lof_seen_high;	/* observed at least one LOF=1 */
	bool psync_locked;

	/* identity / ranging */
	uint8_t onu_id;
	uint32_t eqd_bits;
	bool sn_announced;
	bool overhead_seen;
	bool ranging_seen;

	/* counters, used as M5 acceptance evidence */
	uint32_t ds_ploam_total;
	uint32_t ds_ploam_accepted;
	uint32_t ds_ploam_rejected;
	uint32_t ds_omci_total;
	uint32_t ds_omci_rejected;
	uint32_t transitions;
	uint32_t us_staged;
	uint32_t us_emitted;		/* MUST stay 0 forever in rx_only */

	/* staged upstream messages: a queue that nothing can drain */
	struct gpon_pending_up pending[GPON_MAX_PENDING_UP];
	unsigned pending_count;

	const struct gpon_cfg *cfg;
	char last_error[192];
};

void gpon_sm_init(struct gpon_sm *sm, const struct gpon_cfg *cfg);
int gpon_sm_feed_lof(struct gpon_sm *sm, int lof);
int gpon_sm_feed_psync(struct gpon_sm *sm, int locked);
int gpon_sm_feed_ploam_ds(struct gpon_sm *sm, const uint8_t *buf, size_t len);

/*
 * Drain the staged upstream queue.  Only reachable when the three-lock gate
 * returns GPON_TX_ALLOWED; otherwise it returns -EPERM and leaves the queue
 * untouched so nothing is ever silently transmitted.
 */
int gpon_sm_take_pending_up(struct gpon_sm *sm, const struct gpon_tx_gate *g,
			    struct gpon_pending_up *out);

/* Equalisation delay: (grant - local arrival) mod 2^17, in bits. */
uint32_t gpon_eqd_compute(uint32_t grant_bits, uint32_t local_arrival_bits);

/* Read-only parsers for the bcm6856_gpon_rx debugfs text (M5 interface). */
int gpon_parse_rx_sync_text(const char *text, int *lof, int *psync_locked);
int gpon_parse_ploamd_text(const char *text, int *onu_id);

/* ------------------------------------------------------------------ *
 * Replay engine: drive the state machine from a plain-text fixture.
 * ------------------------------------------------------------------ */
struct gpon_replay_result {
	unsigned lines;
	unsigned applied;
	unsigned failed;
	char first_error[256];
};

int gpon_replay_run(struct gpon_sm *sm, const char *text,
		    struct gpon_replay_result *res);

/* Small text helpers shared by the config and replay code. */
int gpon_hex2bin(const char *hex, uint8_t *out, size_t outmax, size_t *outlen);
int gpon_trim(char *s);

/* ------------------------------------------------------------------ *
 * Lightweight OMCI (G.988 baseline subset)
 * ------------------------------------------------------------------ */
enum gpon_omci_msg_type {
	OMCI_MSG_CREATE			= 0x04,
	OMCI_MSG_DELETE			= 0x06,
	OMCI_MSG_SET			= 0x08,
	OMCI_MSG_GET			= 0x09,
	OMCI_MSG_GET_ALL_ALARMS		= 0x0B,
	OMCI_MSG_GET_ALL_ALARMS_NEXT	= 0x0C,
	OMCI_MSG_MIB_UPLOAD		= 0x0D,
	OMCI_MSG_MIB_UPLOAD_NEXT	= 0x0E,
	OMCI_MSG_MIB_RESET		= 0x0F,
	OMCI_MSG_ALARM_NOTIFICATION	= 0x10,
	OMCI_MSG_ATTRIBUTE_VALUE_CHANGE	= 0x11,
	OMCI_MSG_GET_NEXT		= 0x14,
	OMCI_MSG_SET_TABLE		= 0x18,
	OMCI_MSG_GET_CURRENT_DATA	= 0x1A,
};

enum gpon_omci_result {
	OMCI_RES_SUCCESS		= 0x00,
	OMCI_RES_PROCESSING_ERROR	= 0x01,
	OMCI_RES_NOT_SUPPORTED		= 0x02,
	OMCI_RES_PARAMETER_ERROR	= 0x03,
	OMCI_RES_UNKNOWN_ME		= 0x04,
	OMCI_RES_UNKNOWN_INSTANCE	= 0x05,
	OMCI_RES_TABLE_FULL		= 0x06,
	/*
	 * Local-only code, never written to the wire.  It lets a caller tell
	 * "we know this ME class but this build has no handler" apart from
	 * "we have never heard of this ME class".  Both are loud failures.
	 */
	OMCI_RES_NOT_IMPLEMENTED	= 0x80,
};

const char *gpon_omci_result_str(unsigned result);
const char *gpon_omci_msg_type_str(uint8_t t);

/* ME classes this stack knows about. */
#define OMCI_ME_ONU_DATA			2u
#define OMCI_ME_CARDHOLDER			5u
#define OMCI_ME_CIRCUIT_PACK			11u
#define OMCI_ME_MAC_BRIDGE_PORT_CONFIG		47u	/* 0x002F */
#define OMCI_ME_VLAN_TAGGING_FILTER		84u	/* 0x0054 */
#define OMCI_ME_TCONT				262u	/* 0x0106 */
#define OMCI_ME_GEM_PORT_NETWORK_CTP		268u	/* 0x010C */
#define OMCI_ME_PRIORITY_QUEUE			277u	/* 0x0115 */

struct gpon_omci_msg {
	uint16_t tid;
	uint8_t msg_type;
	uint16_t dev_id;
	uint16_t me_class;
	uint8_t me_inst;
	uint16_t attr_mask;
	uint8_t content[GPON_OMCI_CONTENT_MAX];
	size_t content_len;
};

struct gpon_mib_entry {
	bool used;
	uint16_t me_class;
	uint8_t inst;
	uint8_t attr[GPON_MIB_MAX_ATTR][GPON_MIB_ATTR_LEN];
	uint8_t attr_len[GPON_MIB_MAX_ATTR];
};

struct gpon_omci_ctx {
	struct gpon_mib_entry mib[GPON_MIB_MAX_ENTRIES];
	unsigned mib_count;
	unsigned upload_cursor;
	unsigned upload_total;
	unsigned upload_seq;
	uint32_t handled;
	uint32_t not_implemented;
	uint32_t errors;
	char last_error[192];
};

void gpon_omci_init(struct gpon_omci_ctx *ctx);
int gpon_omci_parse(const uint8_t *buf, size_t len, struct gpon_omci_msg *out);
int gpon_omci_build(const struct gpon_omci_msg *msg, uint8_t *out, size_t outmax,
		    size_t *outlen);
int gpon_omci_handle(struct gpon_omci_ctx *ctx, const struct gpon_omci_msg *req,
		     struct gpon_omci_msg *rsp);
int gpon_omci_mib_add(struct gpon_omci_ctx *ctx, uint16_t me_class, uint8_t inst);
int gpon_omci_mib_set_attr(struct gpon_omci_ctx *ctx, uint16_t me_class,
			   uint8_t inst, unsigned attr, const void *val,
			   size_t len);

/* Feed an OMCI message into the state machine (rejected before O5). */
int gpon_sm_feed_omci_ds(struct gpon_sm *sm, struct gpon_omci_ctx *ctx,
			 const uint8_t *buf, size_t len, struct gpon_omci_msg *rsp);

#endif /* GPON_H */
