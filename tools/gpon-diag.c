/*
 * gpon-diag.c - TEWA-1000G optical module (SFF-8472) diagnostic tool.
 *
 * Read-only by default.  Everything printed comes from the two standard
 * I2C pages of the pluggable optical transceiver:
 *
 *   0x50 (A0h)  identity EEPROM
 *       0      identifier (SFF-8024)
 *       20..35 vendor name
 *       40..55 vendor PN / model
 *       56..59 vendor revision
 *       60..67 vendor serial number
 *       68..75 date code (YYMMDD + lot)
 *       92..94 reserved / diagnostic monitoring type at 92
 *
 *   0x51 (A2h)  digital diagnostics
 *       96..97   temperature, signed, 1/256 C per LSB
 *       98..99   supply voltage, 100 uV per LSB
 *       100..101 TX bias current, 2 uA per LSB
 *       102..103 TX output power, 0.1 uW per LSB
 *       104..105 RX input power, 0.1 uW per LSB
 *       110      status/control: TX_DISABLE, TX_FAULT, RX_LOS ...
 *       111..112 alarm flags
 *       116..117 warning flags
 *
 * The previous scanner printed the raw bytes straight into printf("%s"),
 * which is why the vendor string came out as `"SCTY` followed by binary
 * noise: the EEPROM pads with spaces and 0x00/0xff, and some modules put
 * 0x80.. in the unused tail.  Every field here is sanitised first.
 *
 * --tx-enable / --tx-disable touch exactly one bit: A2h byte 110 bit 6
 * (Soft TX_DISABLE).  That is the only write this tool ever performs, and
 * it is opt-in.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <stdint.h>
#include <math.h>
#include <sys/ioctl.h>
#include <linux/i2c.h>
#include <linux/i2c-dev.h>

#define A0_ADDR		0x50
#define A2_ADDR		0x51

/* A2h byte 110 */
#define ST110_TX_DISABLE_STATE	0x80
#define ST110_SOFT_TX_DISABLE	0x40
#define ST110_TX_FAULT_STATE	0x20
#define ST110_SOFT_TX_FAULT	0x10
#define ST110_RX_LOS_STATE	0x08
#define ST110_SOFT_RX_LOS	0x04
#define ST110_DATA_READY_BAR	0x02

static const char *g_dev = "/dev/i2c-0";

static int i2c_open(const char *path)
{
	int fd = open(path, O_RDWR);

	if (fd < 0)
		fprintf(stderr, "gpon-diag: cannot open %s: %s\n",
			path, strerror(errno));
	return fd;
}

static int read_reg(int fd, unsigned char addr, unsigned char reg,
		    unsigned char *buf, int len)
{
	unsigned char rbuf[1] = { reg };
	struct i2c_msg msgs[2] = {
		{ .addr = addr, .flags = 0,        .len = 1,   .buf = rbuf },
		{ .addr = addr, .flags = I2C_M_RD, .len = len, .buf = buf  },
	};
	struct i2c_rdwr_ioctl_data data = { .msgs = msgs, .nmsgs = 2 };

	return ioctl(fd, I2C_RDWR, &data) >= 0 ? 0 : -1;
}

static int write_reg(int fd, unsigned char addr, unsigned char reg,
		     unsigned char val)
{
	unsigned char buf[2] = { reg, val };
	struct i2c_msg msg = {
		.addr = addr, .flags = 0, .len = 2, .buf = buf,
	};
	struct i2c_rdwr_ioctl_data data = { .msgs = &msg, .nmsgs = 1 };

	return ioctl(fd, I2C_RDWR, &data) >= 0 ? 0 : -1;
}

static int probe_addr(int fd, unsigned char addr)
{
	unsigned char buf;
	struct i2c_msg msg = {
		.addr = addr, .flags = I2C_M_RD, .len = 1, .buf = &buf,
	};
	struct i2c_rdwr_ioctl_data data = { .msgs = &msg, .nmsgs = 1 };

	return ioctl(fd, I2C_RDWR, &data) >= 0;
}

/*
 * Copy an EEPROM ASCII field into out[], dropping everything that is not
 * printable, collapsing the space padding and stopping at the first NUL.
 * This is what removes the trailing garbage the old scanner emitted.
 */
static void sanitize(const unsigned char *in, int len, char *out, int outlen)
{
	int i, n = 0;

	for (i = 0; i < len && n < outlen - 1; i++) {
		unsigned char c = in[i];

		if (c == 0x00 || c == 0xff)
			break;
		if (c < 0x20 || c > 0x7e) {
			/* Skip control/high bytes rather than printing them. */
			continue;
		}
		out[n++] = (char)c;
	}
	/* Trim trailing spaces. */
	while (n > 0 && out[n - 1] == ' ')
		n--;
	out[n] = '\0';
}

static const char *sfp_identifier(unsigned char id)
{
	switch (id) {
	case 0x00: return "Unknown / unspecified";
	case 0x01: return "GBIC";
	case 0x02: return "SFF-8472 module soldered to host (SFF)";
	case 0x03: return "SFP or SFP+";
	case 0x04: return "SFF-8431 SFP+ (10G)";
	case 0x05: return "SFF-8432 XFP";
	case 0x06: return "XENPAK";
	case 0x07: return "X2";
	case 0x08: return "SFF-8472 DWDM SFP";
	case 0x09: return "SFF-8472 CWDM SFP";
	case 0x0b: return "SFP+ (SFF-8431 rev 4.1)";
	case 0x0c: return "SFF-8644 / mini-SAS HD";
	case 0x0d: return "QSFP+";
	case 0x11: return "QSFP28";
	default:   return "reserved / vendor specific";
	}
}

/* 0.1 uW per LSB -> mW and dBm */
static void print_optical_power(const char *name, uint16_t raw)
{
	double mw = raw * 0.0001;

	if (raw == 0) {
		printf("  %-14s : raw=0x%04x   0 uW   (-inf dBm, no light)\n",
		       name, raw);
		return;
	}
	printf("  %-14s : raw=0x%04x   %8.1f uW   %7.2f dBm\n",
	       name, raw, mw * 1000.0, 10.0 * log10(mw));
}

static void print_alarm_byte(const char *label, unsigned char v,
			     const char *b7, const char *b6,
			     const char *b5, const char *b4,
			     const char *b3, const char *b2,
			     const char *b1, const char *b0)
{
	printf("  %s = 0x%02x\n", label, v);
	if (b7) printf("    bit7 %s = %d\n", b7, !!(v & 0x80));
	if (b6) printf("    bit6 %s = %d\n", b6, !!(v & 0x40));
	if (b5) printf("    bit5 %s = %d\n", b5, !!(v & 0x20));
	if (b4) printf("    bit4 %s = %d\n", b4, !!(v & 0x10));
	if (b3) printf("    bit3 %s = %d\n", b3, !!(v & 0x08));
	if (b2) printf("    bit2 %s = %d\n", b2, !!(v & 0x04));
	if (b1) printf("    bit1 %s = %d\n", b1, !!(v & 0x02));
	if (b0) printf("    bit0 %s = %d\n", b0, !!(v & 0x01));
}

static void show_identity(int fd)
{
	unsigned char b[96];
	char s[64];
	unsigned char ident;

	if (!probe_addr(fd, A0_ADDR)) {
		printf("gpon-diag: no answer at 0x%02x (A0h) -- no optical "
		       "module, or the module is held in reset\n", A0_ADDR);
		return;
	}

	memset(b, 0, sizeof(b));
	if (read_reg(fd, A0_ADDR, 0, b, sizeof(b))) {
		printf("gpon-diag: 0x50 read failed: %s\n", strerror(errno));
		return;
	}

	ident = b[0];
	printf("\n=== 0x50 (A0h) identity EEPROM ===\n");
	printf("  Identifier     : 0x%02x  %s\n", ident,
	       sfp_identifier(ident));

	sanitize(&b[20], 16, s, sizeof(s));
	printf("  Vendor name    : \"%s\"\n", s);

	sanitize(&b[40], 16, s, sizeof(s));
	printf("  Vendor PN      : \"%s\"\n", s);

	sanitize(&b[56], 4, s, sizeof(s));
	printf("  Vendor rev     : \"%s\"\n", s);

	sanitize(&b[60], 16, s, sizeof(s));
	printf("  Vendor SN      : \"%s\"\n", s);

	sanitize(&b[68], 8, s, sizeof(s));
	printf("  Date code      : \"%s\"\n", s);

	printf("  Diagnostics    : 0x%02x (A2h %s)\n", b[92],
	       (b[92] & 0x40) ? "implemented" : "NOT implemented");
	printf("  Connector      : 0x%02x\n", b[2]);
	printf("  Encoding       : 0x%02x\n", b[11]);
	printf("  BR, nominal    : %u x 100 MBd\n", b[12]);
}

static void show_ddm(int fd)
{
	unsigned char b[32];
	int16_t temp;
	uint16_t vcc, bias, txp, rxp;
	unsigned char st110;

	if (!probe_addr(fd, A2_ADDR)) {
		printf("gpon-diag: no answer at 0x%02x (A2h) -- module does not "
		       "expose DDM\n", A2_ADDR);
		return;
	}

	memset(b, 0, sizeof(b));
	if (read_reg(fd, A2_ADDR, 96, b, sizeof(b))) {
		printf("gpon-diag: 0x51 read failed: %s\n", strerror(errno));
		return;
	}

	temp = (int16_t)((b[0] << 8) | b[1]);
	vcc  = (uint16_t)((b[2] << 8) | b[3]);
	bias = (uint16_t)((b[4] << 8) | b[5]);
	txp  = (uint16_t)((b[6] << 8) | b[7]);
	rxp  = (uint16_t)((b[8] << 8) | b[9]);
	st110 = b[14];

	printf("\n=== 0x51 (A2h) SFF-8472 diagnostics ===\n");
	printf("  Temperature    : raw=%6d   %8.2f C\n", temp, temp / 256.0);
	printf("  Supply voltage : raw=0x%04x   %8.4f V\n", vcc, vcc * 0.0001);
	printf("  TX bias        : raw=0x%04x   %8.2f mA\n", bias, bias * 0.002);
	print_optical_power("TX output pwr", txp);
	print_optical_power("RX input pwr", rxp);

	printf("\n  --- status / control (A2h byte 110) = 0x%02x ---\n", st110);
	printf("    TX_DISABLE (state)   = %d\n",
	       !!(st110 & ST110_TX_DISABLE_STATE));
	printf("    Soft TX_DISABLE      = %d\n",
	       !!(st110 & ST110_SOFT_TX_DISABLE));
	printf("    TX_FAULT (state)     = %d\n",
	       !!(st110 & ST110_TX_FAULT_STATE));
	printf("    Soft TX_FAULT        = %d\n",
	       !!(st110 & ST110_SOFT_TX_FAULT));
	printf("    RX_LOS (state)       = %d  %s\n",
	       !!(st110 & ST110_RX_LOS_STATE),
	       (st110 & ST110_RX_LOS_STATE) ? "(no receive light)" :
					      "(receive light present)");
	printf("    Soft RX_LOS          = %d\n",
	       !!(st110 & ST110_SOFT_RX_LOS));
	printf("    Data_Ready_Bar       = %d\n",
	       !!(st110 & ST110_DATA_READY_BAR));

	print_alarm_byte("Alarm flags  (A2h 111)", b[15],
			 "Temp high alarm", "Temp low alarm",
			 "Vcc high alarm", "Vcc low alarm",
			 "Bias high alarm", "Bias low alarm",
			 "TX pwr high alarm", "TX pwr low alarm");
	print_alarm_byte("Alarm flags  (A2h 112)", b[16],
			 "RX pwr high alarm", "RX pwr low alarm",
			 NULL, NULL, NULL, NULL, NULL, NULL);
	print_alarm_byte("Warn flags   (A2h 116)", b[20],
			 "Temp high warn", "Temp low warn",
			 "Vcc high warn", "Vcc low warn",
			 "Bias high warn", "Bias low warn",
			 "TX pwr high warn", "TX pwr low warn");
	print_alarm_byte("Warn flags   (A2h 117)", b[21],
			 "RX pwr high warn", "RX pwr low warn",
			 NULL, NULL, NULL, NULL, NULL, NULL);
}

static void show_scan(int fd)
{
	int a, found = 0;

	printf("gpon-diag: scanning %s (0x08..0x77, 1-byte-read probe)\n",
	       g_dev);
	for (a = 0x08; a <= 0x77; a++) {
		if (probe_addr(fd, (unsigned char)a)) {
			printf("  0x%02x  ACK\n", a);
			found++;
		}
	}
	printf("gpon-diag: %d device(s) responded\n", found);
}

/* Soft TX_DISABLE is the only bit this tool ever writes. */
static int set_tx_disable(int fd, int disable)
{
	unsigned char st;
	unsigned char nv;

	if (read_reg(fd, A2_ADDR, 110, &st, 1)) {
		fprintf(stderr, "gpon-diag: cannot read A2h 110: %s\n",
			strerror(errno));
		return -1;
	}

	nv = disable ? (st | ST110_SOFT_TX_DISABLE)
		     : (st & ~ST110_SOFT_TX_DISABLE);

	if (nv == st) {
		printf("gpon-diag: Soft TX_DISABLE already %d, nothing written\n",
		       disable);
		return 0;
	}

	if (write_reg(fd, A2_ADDR, 110, nv)) {
		fprintf(stderr, "gpon-diag: write A2h 110 failed: %s\n",
			strerror(errno));
		return -1;
	}

	printf("gpon-diag: Soft TX_DISABLE %s (A2h 110: 0x%02x -> 0x%02x)\n",
	       disable ? "SET (laser off)" : "CLEARED (laser on)", st, nv);
	return 0;
}

static void usage(const char *argv0)
{
	printf("usage: %s [-d DEV] [--scan] [--id] [--ddm] "
	       "[--tx-enable|--tx-disable] [--all]\n"
	       "\n"
	       "  -d DEV        i2c device node (default %s)\n"
	       "  --scan        probe 0x08..0x77\n"
	       "  --id          dump the 0x50 identity EEPROM\n"
	       "  --ddm         dump the 0x51 SFF-8472 diagnostics\n"
	       "  --tx-enable   clear Soft TX_DISABLE (laser on)\n"
	       "  --tx-disable  set Soft TX_DISABLE (laser off)\n"
	       "  --all         --scan --id --ddm (default when no option)\n"
	       "\n"
	       "Read-only unless --tx-enable/--tx-disable is given.\n",
	       argv0, g_dev);
}

int main(int argc, char **argv)
{
	int fd;
	int do_scan = 0, do_id = 0, do_ddm = 0, tx = 0, rc = 0;
	int i;

	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-d") && i + 1 < argc) {
			g_dev = argv[++i];
		} else if (!strcmp(argv[i], "--scan")) {
			do_scan = 1;
		} else if (!strcmp(argv[i], "--id")) {
			do_id = 1;
		} else if (!strcmp(argv[i], "--ddm")) {
			do_ddm = 1;
		} else if (!strcmp(argv[i], "--all")) {
			do_scan = do_id = do_ddm = 1;
		} else if (!strcmp(argv[i], "--tx-enable")) {
			tx = -1;
		} else if (!strcmp(argv[i], "--tx-disable")) {
			tx = 1;
		} else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
			usage(argv[0]);
			return 0;
		} else {
			fprintf(stderr, "gpon-diag: unknown argument '%s'\n",
				argv[i]);
			usage(argv[0]);
			return 2;
		}
	}

	if (!do_scan && !do_id && !do_ddm && !tx)
		do_scan = do_id = do_ddm = 1;

	fd = i2c_open(g_dev);
	if (fd < 0)
		return 1;

	if (do_scan)
		show_scan(fd);
	if (do_id)
		show_identity(fd);
	if (do_ddm)
		show_ddm(fd);
	if (tx)
		rc = set_tx_disable(fd, tx > 0);

	close(fd);
	return rc ? 1 : 0;
}
