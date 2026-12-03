// SPDX-License-Identifier: GPL-2.0+
/*
 * cfefind — locate the CFE image still resident in DDR, then find the code
 * that references its network strings.
 *
 * CFE chain-loads U-Boot, so its RAM image is still in DDR.  Unlike the UBI
 * copy in flash, the DDR copy is:
 *   - plain little-endian AArch64 (no 16-bit byte swap)
 *   - already relocated, so adrp targets are real addresses
 *
 * Strategy:
 *   1. memcmp-scan DRAM (below where U-Boot was loaded at 0x10000000) for
 *      "TX packets:" / "No active ports" / "Dropped packets from Invalid".
 *   2. When a string is found at str_addr, scan the same region for ADRP+ADD
 *      instruction pairs whose computed target == str_addr.
 *   3. Print the ~128 words around the matching code so it can be
 *      disassembled offline.
 *
 * Scan ranges are configurable to avoid clobbering live data.  We only read.
 */

#include <common.h>
#include <command.h>
#include <asm/io.h>
#include <linux/delay.h>

struct needle {
	const char *s;
	int len;
	u64 addr;
};

static struct needle needles[] = {
	{ "Failed to retrieve boot CFE version from dtb", 46, 0 },
	{ "brcm_cfever", 11, 0 },
	{ "%s: %d.%d.%d-%d.%d", 20, 0 },
	{ "No active ports", 16, 0 },
};

static int memeq(const void *p, const char *s, int n)
{
	return __builtin_memcmp(p, s, n) == 0;
}

/* Scan [start,end) byte-by-byte for the needles.  Returns count found. */
static int scan_strings(u64 start, u64 end)
{
	u64 p;
	int i, found = 0;

	for (p = start; p < end; p++) {
		for (i = 0; i < (int)ARRAY_SIZE(needles); i++) {
			if (needles[i].addr)
				continue;			/* already found */
			if (memeq((const void *)p, needles[i].s, needles[i].len)) {
				needles[i].addr = p;
				printf("cfefind: '%s' @ 0x%llx\n",
				       needles[i].s, (unsigned long long)p);
				found++;
			}
		}
		if (found == (int)ARRAY_SIZE(needles))
			break;
	}

	return found;
}

/*
 * Decode an ADRP+ADD pair at address pc:
 *   adrp Xd, immlo:immhi   -> page = align(pc,4096) + imm*4096
 *   add  Xn, Xd, #imm12    -> target = page + imm12     (n == d)
 * Return 1 and set *target when the pair matches.
 */
static int adrp_add_target(u64 pc, u64 *target)
{
	u32 w1 = readl((void *)pc);
	u32 w2 = readl((void *)(pc + 4));
	u64 page, imm;
	int immlo, immhi, rd;

	if ((w1 & 0x9f000000) != 0x90000000)		/* ADRP */
		return 0;
	if ((w2 & 0x7f800000) != 0x11000000)		/* ADD immediate */
		return 0;

	rd = w1 & 0x1f;
	if (((w2 >> 5) & 0x1f) != rd || (w2 & 0x1f) != rd)
		return 0;

	immlo = (w1 >> 29) & 3;
	immhi = (w1 >> 5) & 0x7ffff;
	imm = (((u64)immhi << 2) | immlo);
	if (imm & (1ULL << 20))
		imm |= ~((1ULL << 21) - 1);		/* sign extend 21-bit */

	page = (pc & ~((u64)0xfff)) + (imm << 12);
	*target = page + ((w2 >> 10) & 0xfff);
	return 1;
}

/* Also handle ADR (page-relative, no add). */
static int adr_target(u64 pc, u64 *target)
{
	u32 w = readl((void *)pc);
	u64 imm;
	int immlo, immhi;

	if ((w & 0x9f000000) != 0x10000000)		/* ADR */
		return 0;
	immlo = (w >> 29) & 3;
	immhi = (w >> 5) & 0x7ffff;
	imm = (((u64)immhi << 2) | immlo);
	if (imm & (1ULL << 20))
		imm |= ~((1ULL << 21) - 1);
	/* ADR: byte offset from PC (not page-based) */
	*target = pc + imm;
	return 1;
}

static void dump_words(u64 addr, int n)
{
	int i;

	for (i = 0; i < n; i += 4) {
		printf("  0x%llx: %08x %08x %08x %08x\n",
		       (unsigned long long)(addr + i * 4),
		       readl((void *)(addr + i * 4)),
		       readl((void *)(addr + i * 4 + 4)),
		       readl((void *)(addr + i * 4 + 8)),
		       readl((void *)(addr + i * 4 + 12)));
	}
}

static int do_cfefind(struct cmd_tbl *cmdtp, int flag, int argc,
		      char *const argv[])
{
	u64 start = 0x0, end = 0x0ff00000;
	u64 scan_step = 4;
	int i, refs = 0;

	if (argc >= 2)
		start = simple_strtoull(argv[1], NULL, 16);
	if (argc >= 3)
		end = simple_strtoull(argv[2], NULL, 16);

	printf("cfefind: scanning strings in [0x%llx, 0x%llx)\n",
	       (unsigned long long)start, (unsigned long long)end);

	memset(needles, 0, sizeof(needles));
	needles[0].s = "Failed to retrieve boot CFE version from dtb"; needles[0].len = 46;
	needles[1].s = "brcm_cfever";       needles[1].len = 11;
	needles[2].s = "%s: %d.%d.%d-%d.%d"; needles[2].len = 20;
	needles[3].s = "No active ports";   needles[3].len = 16;

	if (!scan_strings(start, end)) {
		printf("cfefind: no strings found\n");
		return CMD_RET_FAILURE;
	}

	/* For each found string, scan for ADRP+ADD / ADR references. */
	for (i = 0; i < (int)ARRAY_SIZE(needles); i++) {
		u64 sa = needles[i].addr;
		u64 pc;

		if (!sa)
			continue;

		printf("\ncfefind: '%s' @ 0x%llx — searching references...\n",
		       needles[i].s, (unsigned long long)sa);

		/* First: literal-pool 64-bit pointers to this string */
		{
			u64 q, *pq;
			for (q = start; q + 8 < end; q += 8) {
				pq = (u64 *)q;
				if (*pq == sa) {
					printf("cfefind: POINTER @ 0x%llx -> 0x%llx\n",
					       (unsigned long long)q, (unsigned long long)sa);
					dump_words(q - 64 > start ? q - 64 : start, 128);
					refs++;
					if (refs >= 4)
						goto done;
				}
			}
		}

		for (pc = start; pc + 8 < end; pc += scan_step) {
			u64 tgt = 0;

			if (adrp_add_target(pc, &tgt) && tgt == sa) {
				printf("cfefind: ADRP+ADD ref @ 0x%llx (target 0x%llx)\n",
				       (unsigned long long)pc, (unsigned long long)tgt);
				/* dump the function context around the reference */
				dump_words(pc - 64 > start ? pc - 64 : start, 128);
				refs++;
				if (refs >= 4)
					goto done;
			}
			if (adr_target(pc, &tgt) && tgt == sa) {
				printf("cfefind: ADR ref @ 0x%llx (target 0x%llx)\n",
				       (unsigned long long)pc, (unsigned long long)tgt);
				dump_words(pc - 64 > start ? pc - 64 : start, 128);
				refs++;
				if (refs >= 4)
					goto done;
			}
		}
	}

done:
	printf("\ncfefind: done, %d references dumped\n", refs);
	return refs ? CMD_RET_SUCCESS : CMD_RET_FAILURE;
}

U_BOOT_CMD(cfefind, 3, 1, do_cfefind,
	   "find CFE image in DDR and code that references its strings",
	   "[start-hex] [end-hex]  (default 0x0..0x0ff00000)");
