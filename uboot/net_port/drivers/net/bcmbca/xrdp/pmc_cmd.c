// SPDX-License-Identifier: GPL-2.0+
/*
 * pmc / rnr diagnostics for BCM6856 XRDP.
 *
 *   pmcprobe            read-only dump of every XRDP BPCM and its zones
 *   pmcpower <dev-hex>  raise pwr_up_req on that domain's zone 0 and poll
 *   pmcrestore          undo the last pmcpower
 *   pmczone <dev> <z>   read one zone register
 *   rnraudit            read-only Runner core audit
 *
 * pmcpower is the only command that writes a power-domain register.  It keeps
 * blk_reset_assert asserted so a core that comes up cannot execute stray
 * microcode, and it journals the original value for pmcrestore.
 */

#include <common.h>
#include <command.h>
#include <linux/errno.h>

#include "bcmbca_xrdp_pmc_api.h"

/*
 * Accept both the full PMB address (0x100a, bus in [13:12]) and a bare
 * device number (0x0a).  All XRDP BPCMs sit on PMB bus 1, so a value without
 * bus bits is taken to mean "bus 1, this device".
 */
static u32 parse_pmb_dev(const char *arg)
{
	unsigned long v = simple_strtoul(arg, NULL, 16);

	if (!(v & 0x3000))		/* no bus field supplied */
		v = (v & 0xff) | (1 << 12);
	return (u32)v;
}

static int do_pmctrace(struct cmd_tbl *cmdtp, int flag, int argc,
		       char *const argv[])
{
	int on = (argc >= 2) ? simple_strtol(argv[1], NULL, 10) : 1;

	bcmbca_pmc_set_trace(on);
	printf("pmctrace: %s\n", on ? "on" : "off");
	return CMD_RET_SUCCESS;
}

static int do_pmcreg(struct cmd_tbl *cmdtp, int flag, int argc,
		     char *const argv[])
{
	u32 dev, off, v = 0;
	int rc;

	if (argc < 3)
		return CMD_RET_USAGE;

	dev = parse_pmb_dev(argv[1]);
	off = simple_strtoul(argv[2], NULL, 0);

	rc = bcmbca_pmc_read_reg(dev, off, &v);
	if (rc) {
		printf("pmcreg: read failed rc=%d\n", rc);
		return CMD_RET_FAILURE;
	}
	printf("pmcreg: dev=%04x off=%u = %08x\n", dev, off, v);
	return CMD_RET_SUCCESS;
}

static int do_pmcprobe(struct cmd_tbl *cmdtp, int flag, int argc,
		       char *const argv[])
{
	bcmbca_xrdp_pmc_probe();
	bcmbca_xrdp_rnr_audit();
	return CMD_RET_SUCCESS;
}

static int do_pmcpower(struct cmd_tbl *cmdtp, int flag, int argc,
		       char *const argv[])
{
	u32 dev;
	int rc, cycles = 50, release_reset = 0;

	if (argc < 2)
		return CMD_RET_USAGE;

	dev = parse_pmb_dev(argv[1]);
	if (argc >= 3)
		cycles = simple_strtol(argv[2], NULL, 10);
	if (argc >= 4)
		release_reset = simple_strtol(argv[3], NULL, 10);

	printf("pmcpower: dev=%04x release_reset=%d\n", dev, release_reset);

	rc = bcmbca_pmc_powerup_probe_ex(dev, cycles, release_reset);
	if (rc == 0)
		return CMD_RET_SUCCESS;
	if (rc == -EAGAIN) {
		printf("pmcpower: no power-state change\n");
		return CMD_RET_FAILURE;
	}
	printf("pmcpower: transfer error rc=%d\n", rc);
	return CMD_RET_FAILURE;
}

static int do_pmcrestore(struct cmd_tbl *cmdtp, int flag, int argc,
			 char *const argv[])
{
	int rc = bcmbca_pmc_restore_last();

	if (rc) {
		printf("pmcrestore: nothing to restore (rc=%d)\n", rc);
		return CMD_RET_FAILURE;
	}
	return CMD_RET_SUCCESS;
}

static int do_pmczone(struct cmd_tbl *cmdtp, int flag, int argc,
		      char *const argv[])
{
	u32 dev;
	unsigned long zone;
	u32 v = 0;
	int rc;

	if (argc < 3)
		return CMD_RET_USAGE;

	dev = parse_pmb_dev(argv[1]);
	zone = simple_strtoul(argv[2], NULL, 10);

	rc = bcmbca_pmc_read_zone(dev, (u32)zone, &v);
	if (rc) {
		printf("pmczone: read failed rc=%d\n", rc);
		return CMD_RET_FAILURE;
	}
	printf("pmczone: dev=%04x zone=%lu (reg %lu) = %08x\n",
	       dev, zone, zone + 32, v);
	return CMD_RET_SUCCESS;
}

static int do_rnraudit(struct cmd_tbl *cmdtp, int flag, int argc,
		       char *const argv[])
{
	bcmbca_xrdp_rnr_audit();
	return CMD_RET_SUCCESS;
}

U_BOOT_CMD(pmctrace, 2, 1, do_pmctrace,
	   "enable/disable verbose PMB transaction tracing",
	   "[0|1]");

U_BOOT_CMD(pmcprobe, 1, 1, do_pmcprobe,
	   "dump XRDP BPCM domains and zones (read-only)",
	   "\n    - reads id/caps/control and every zone of xrdp and rc0..rc5");

U_BOOT_CMD(pmcpower, 4, 1, do_pmcpower,
	   "raise pwr_up_req on one XRDP BPCM domain (zone 0)",
	   "<dev-hex> [verify-cycles] [release-reset]\n"
	   "    - read-modify-write keeps R/O bits and blk_reset_assert;\n"
	   "      dev is a PMB address such as 10b for xrdp_rc0");

U_BOOT_CMD(pmcrestore, 1, 1, do_pmcrestore,
	   "undo the last pmcpower",
	   "\n    - writes back the journalled original zone value");

U_BOOT_CMD(pmcreg, 3, 1, do_pmcreg,
	   "read a BPCM register by absolute offset",
	   "<dev-hex> <offset>   (0=ID 1=CAPS 3=STATUS 4=CONTROL 32+z=zone z)");

U_BOOT_CMD(pmczone, 3, 1, do_pmczone,
	   "read one XRDP BPCM zone register",
	   "<dev-hex> <zone>");

U_BOOT_CMD(rnraudit, 1, 1, do_rnraudit,
	   "audit Runner cores (read-only)",
	   "\n    - reports per-core mapped/writable and NOP fill");
