/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * gpon_ploamd.c -- M3 userspace PLOAM/OMCI supervisor, RX-only.
 *
 * Subcommands:
 *   status      print config, TX gate verdict, state and counters
 *   config      print the resolved UCI configuration
 *   txcheck     print the three-lock verdict; exit non-zero unless all three
 *               locks are released (in this build they never are)
 *   replay FILE drive the state machine from a text fixture
 *   selftest    run the built-in O1..O5 ladder smoke test
 *
 * The daemon never opens /dev/mem, never touches a serial port, never talks
 * to 192.168.1.1 and never starts a TFTP server.  Its only inputs are the
 * UCI text file and, on a real ONT, the read-only debugfs attributes
 * published by kmod-bcm6856-gpon-rx.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "gpon.h"

#define UCI_CONFIG_DEFAULT "/etc/config/gpon"
#define DBG_RX_SYNC "/sys/kernel/debug/bcm6856_gpon_rx/rx_sync"

static void usage(void)
{
	printf(
	"gpon-ploamd -- BCM6856 (TEWA-1000G) M3 PLOAM/OMCI supervisor, RX-only\n"
	"\n"
	"  gpon-ploamd status                 config + TX gate + counters\n"
	"  gpon-ploamd config                 resolved UCI configuration\n"
	"  gpon-ploamd txcheck                three-lock TX gate verdict\n"
	"  gpon-ploamd replay FILE            drive the state machine from text\n"
	"  gpon-ploamd selftest               built-in O1..O5 ladder smoke test\n"
	"  gpon-ploamd -h | --help            this text\n"
	"\n"
	"Options:\n"
	"  -c, --config FILE   UCI config path (default " UCI_CONFIG_DEFAULT ")\n"
	"      --tx-ack=TOKEN  upstream acknowledgement token; inert unless all\n"
	"                      three locks are simultaneously released:\n"
	"                        lock1 compile-time GPON_ALLOW_TX\n"
	"                        lock2 " GPON_TX_AUTH_FILE " present\n"
	"                        lock3 mode=tx AND this token\n"
	"\n"
	"The upstream transmit path is compiled out of this binary.  Nothing\n"
	"here can make the laser emit.\n");
}

static int read_whole(const char *path, char *buf, size_t buflen)
{
	FILE *f = fopen(path, "r");
	size_t n;

	if (!f)
		return GPON_E_IO;
	n = fread(buf, 1, buflen - 1, f);
	fclose(f);
	buf[n] = '\0';
	return GPON_OK;
}

static void print_status(const struct gpon_cfg *cfg)
{
	struct gpon_sm sm;
	struct gpon_tx_gate gate;
	char dump[512];
	char buf[2048];

	printf("=== gpon-ploamd status ===\n");
	gpon_cfg_dump(cfg, dump, sizeof(dump));
	printf("%s", dump);

	memset(&gate, 0, sizeof(gate));
	gate.mode_tx = cfg->mode == GPON_MODE_TX;
	gate.auth_file_present = access(GPON_TX_AUTH_FILE, F_OK) == 0;
	printf("tx_gate_lock2_auth_file=%s\n",
	       gate.auth_file_present ? "present" : "absent");
	printf("tx_gate_verdict=%s\n", gpon_tx_verdict_str(gpon_tx_gate_eval(&gate)));

	gpon_sm_init(&sm, cfg);
	printf("state=%s (initial, no downstream feed yet)\n",
	       gpon_state_str(sm.state));

	if (read_whole(DBG_RX_SYNC, buf, sizeof(buf)) == GPON_OK) {
		int lof = 1, psync = 0;

		if (gpon_parse_rx_sync_text(buf, &lof, &psync) == GPON_OK) {
			printf("debugfs rx_sync: LOF=%d PSYNC=%d\n", lof, psync);
			gpon_sm_feed_psync(&sm, psync);
			gpon_sm_feed_lof(&sm, lof);
			printf("state_after_debugfs=%s\n", gpon_state_str(sm.state));
		}
	} else {
		printf("debugfs rx_sync: unavailable (driver not loaded)\n");
	}
	printf("us_staged=%u us_emitted=%u (us_emitted must stay 0)\n",
	       sm.us_staged, sm.us_emitted);
	printf("last_error=%s\n", sm.last_error);
}

static int cmd_selftest(void)
{
	struct gpon_cfg cfg;
	struct gpon_sm sm;
	uint8_t content[GPON_PLOAM_CONTENT_LEN] = { 0 };
	uint8_t msg[GPON_PLOAM_LEN];
	int fails = 0;

	gpon_cfg_defaults(&cfg);
	gpon_cfg_set_sn(&cfg, "TCLG1A2B3C4D");
	gpon_sm_init(&sm, &cfg);

	gpon_sm_feed_psync(&sm, 1);
	/* No downstream level observed yet: LOF=0 alone must not advance. */
	if (gpon_sm_feed_lof(&sm, 0) == GPON_OK ||
	    sm.state != GPON_ST_O1_INITIAL) {
		printf("FAIL O1->O2 must need a LOF 1->0 edge\n");
		fails++;
	}
	gpon_sm_feed_lof(&sm, 1);
	if (gpon_sm_feed_lof(&sm, 0) != GPON_OK ||
	    sm.state != GPON_ST_O2_STANDBY) {
		printf("FAIL expected O2, got %s\n", gpon_state_str(sm.state));
		fails++;
	}

	content[0] = 0x0c;
	content[3] = 0x30;
	content[4] = 0x2c;
	gpon_ploam_build(0xff, PLOAM_DS_UPSTREAM_OVERHEAD, content, msg);
	if (gpon_sm_feed_ploam_ds(&sm, msg, sizeof(msg)) ||
	    sm.state != GPON_ST_O3_SERIAL_NUMBER) {
		printf("FAIL expected O3, got %s\n", gpon_state_str(sm.state));
		fails++;
	}

	memset(content, 0, sizeof(content));
	content[0] = 0x00;
	content[1] = 0x00;
	content[2] = 0x10;
	content[3] = 0x00;
	gpon_ploam_build(0xff, PLOAM_DS_RANGING_TIME, content, msg);
	if (gpon_sm_feed_ploam_ds(&sm, msg, sizeof(msg)) ||
	    sm.state != GPON_ST_O4_RANGING || sm.eqd_bits != 4096) {
		printf("FAIL expected O4 with EqD 4096, got %s EqD=%u\n",
		       gpon_state_str(sm.state), sm.eqd_bits);
		fails++;
	}

	memset(content, 0, sizeof(content));
	content[0] = 0x05;
	memcpy(&content[1], cfg.sn, GPON_SN_LEN);
	gpon_ploam_build(0xff, PLOAM_DS_ASSIGN_ONU_ID, content, msg);
	if (gpon_sm_feed_ploam_ds(&sm, msg, sizeof(msg)) ||
	    sm.state != GPON_ST_O5_OPERATION || sm.onu_id != 5) {
		printf("FAIL expected O5 with ONU-ID 5, got %s id=%u (%s)\n",
		       gpon_state_str(sm.state), sm.onu_id, sm.last_error);
		fails++;
	}

	if (sm.us_emitted != 0) {
		printf("FAIL %u upstream messages were emitted\n", sm.us_emitted);
		fails++;
	}
	if (fails) {
		printf("selftest: FAILED (%d)\n", fails);
		return 1;
	}
	printf("selftest: OK (O1->O2->O3->O4->O5, EqD=%u, ONU-ID=%u, "
	       "us_staged=%u us_emitted=%u)\n",
	       sm.eqd_bits, sm.onu_id, sm.us_staged, sm.us_emitted);
	return 0;
}

static int cmd_replay(const char *path)
{
	struct gpon_cfg cfg;
	struct gpon_sm sm;
	struct gpon_replay_result res;
	char text[65536];
	int rc;

	gpon_cfg_defaults(&cfg);
	gpon_cfg_set_sn(&cfg, "TCLG1A2B3C4D");
	if (read_whole(path, text, sizeof(text))) {
		fprintf(stderr, "gpon-ploamd: cannot read %s\n", path);
		return 2;
	}
	gpon_sm_init(&sm, &cfg);
	rc = gpon_replay_run(&sm, text, &res);
	printf("replay %s: lines=%u checks_ok=%u failed=%u final=%s\n",
	       path, res.lines, res.applied, res.failed,
	       gpon_state_str(sm.state));
	printf("  us_staged=%u us_emitted=%u\n", sm.us_staged, sm.us_emitted);
	if (res.failed)
		printf("  first_error=%s\n", res.first_error);
	return rc ? 1 : 0;
}

int main(int argc, char **argv)
{
	struct gpon_cfg cfg;
	const char *cfgpath = UCI_CONFIG_DEFAULT;
	const char *cmd = NULL;
	const char *arg = NULL;
	const char *txack = NULL;
	char err[256] = "";
	int i;

	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
			usage();
			return 0;
		} else if (!strcmp(argv[i], "-c") || !strcmp(argv[i], "--config")) {
			if (++i >= argc) {
				fprintf(stderr, "gpon-ploamd: %s needs a value\n",
					argv[i - 1]);
				return 2;
			}
			cfgpath = argv[i];
		} else if (!strncmp(argv[i], "--tx-ack=", 9)) {
			txack = argv[i] + 9;
		} else if (argv[i][0] == '-') {
			fprintf(stderr, "gpon-ploamd: unknown option %s\n", argv[i]);
			return 2;
		} else if (!cmd) {
			cmd = argv[i];
		} else {
			arg = argv[i];
		}
	}

	if (!cmd) {
		usage();
		return 2;
	}

	gpon_cfg_defaults(&cfg);
	if (gpon_cfg_parse_file(&cfg, cfgpath, err, sizeof(err)) != GPON_OK) {
		/*
		 * A missing config file is normal on a fresh box.  Defaults keep
		 * the mode at rx_only, so an absent file can never enable TX.
		 */
		if (err[0])
			fprintf(stderr,
				"gpon-ploamd: %s (using rx_only defaults)\n", err);
	}

	if (!strcmp(cmd, "status")) {
		print_status(&cfg);
		return 0;
	}
	if (!strcmp(cmd, "config")) {
		char dump[512];

		gpon_cfg_dump(&cfg, dump, sizeof(dump));
		printf("%s", dump);
		return 0;
	}
	if (!strcmp(cmd, "txcheck")) {
		struct gpon_tx_gate gate;
		enum gpon_tx_verdict v;

		memset(&gate, 0, sizeof(gate));
		gate.mode_tx = cfg.mode == GPON_MODE_TX;
		gate.cli_ack = txack && !strcmp(txack, GPON_TX_ACK_TOKEN);
		gate.auth_file_present = access(GPON_TX_AUTH_FILE, F_OK) == 0;
		v = gpon_tx_gate_eval(&gate);
		printf("lock1_compiled_in=%d lock2_auth_file=%d "
		       "lock3_mode_tx=%d lock3_ack=%d\n",
		       GPON_TX_COMPILED_IN, gate.auth_file_present,
		       gate.mode_tx, gate.cli_ack);
		printf("verdict=%s\n", gpon_tx_verdict_str(v));
		return v == GPON_TX_ALLOWED ? 0 : 1;
	}
	if (!strcmp(cmd, "replay")) {
		if (!arg) {
			fprintf(stderr, "gpon-ploamd: replay needs a FILE\n");
			return 2;
		}
		return cmd_replay(arg);
	}
	if (!strcmp(cmd, "selftest"))
		return cmd_selftest();

	fprintf(stderr, "gpon-ploamd: unknown command '%s'\n", cmd);
	usage();
	return 2;
}
