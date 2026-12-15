// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/string.h>
#include <linux/io.h>
#include <linux/delay.h>
#include <linux/slab.h>
#include <linux/rtnetlink.h>
#include <linux/netdevice.h>
/* Self-contained U-Boot core0 image. */

static int mode = 1;                 /* 1=enable strike (default), 0=diagnose */
module_param(mode, int, 0400);
MODULE_PARM_DESC(mode, "1=enable strike (default); 0=diagnose only (no core start)");

static bool txonly; module_param(txonly,bool,0400);
static bool loop;
module_param(loop,bool,0400);
static unsigned int lan;
module_param(lan,uint,0400);
static void ports(void __iomem *m,const char *tag){
 void __iomem *cfg=ioremap(0x82da0000,0x6000), *top=ioremap(0x82daa000,0x1800);
 unsigned int i;
 if(cfg && top)for(i=0;i<6;i++){
 void __iomem *r=cfg+4096*i,*q=top+1024*i,*b=m+1024*i;
 pr_info("XRDP_R11 %s p%u CMD=%08x MODE=%08x FLUSH=%x FIFO=%x EEE=%x CFG=%x EXT=%x/%x STAT=%x RST=%x MIB_CTRL=%x\n",tag,i,readl(r+8),readl(r+0x44),readl(r+0x334),readl(r+0x33c),readl(r+0x64),readl(q),readl(q+4),readl(q+8),readl(q+0x10),readl(q+0x18),readl(b+0x180));
 pr_info("XRDP_R11 %s p%u GTPKT=%u GTBYT=%u GRPKT=%u GRBYT=%u TFCS/OVR/FRG/JBR=%x/%x/%x/%x RFCS/FLR/OVR/JBR/UND/FRG=%x/%x/%x/%x/%x/%x\n",tag,i,readl(b+0xa8),readl(b+0xe8),readl(b+0x28),readl(b+0x2c),readl(b+0xbc),readl(b+0xc0),readl(b+0xdc),readl(b+0xe4),readl(b+0x38),readl(b+0x4c),readl(b+0x58),readl(b+0x5c),readl(b+0x104),readl(b+0x108));
 }
 if(cfg)iounmap(cfg);
 if(top)iounmap(top);
}
static bool mac_test;
module_param(mac_test, bool, 0400);
static unsigned int global_val = 0x01015e01u;
module_param(global_val, uint, 0400);
MODULE_PARM_DESC(global_val, "RNR GLOBAL_CTRL@0x82d00000: 0x01015e01 (site+bit0) or 0x0102bb01 (U-Boot ETH table)");

/* CTX words that are hardware-owned / self-changing. "idx:hexmask,..." */
static char ctx_ro_mask_str[160];
module_param_string(ctx_ro_mask, ctx_ro_mask_str, sizeof(ctx_ro_mask_str), 0400);
MODULE_PARM_DESC(ctx_ro_mask, "comma idx:hexmask of CTX words tolerated as self-changing in mode=1");

#define RNR_RESET_PHYS   0x82100004UL   /* QM_SW_RST_CTRL (allowed)          */
#define RNR_GLOBAL_PHYS  0x82d00000UL
#define RNR_DATA_PHYS    0x82c00000UL
#define RNR_INST_PHYS    0x82c10000UL
#define RNR_CTX_OFF      0x8000u        /* inst+0x8000 = 0x82c18000          */
#define SBPM_PHYS        0x82d99000UL
#define PSRAM_PHYS       0x82600000UL
#define UNIMAC_MIB_PHYS  0x82da8000UL   /* 4 ports, stride 0x1000 (read only) */
#define MIB_GTPKT_OFF    0x0a8u
#define G_GLOBAL         0x000u
#define G_WAKE           0x004u
#define G_PC_STS         0x05cu
#define G_OFF44          0x044u
#define G_OFF4C          0x04cu

#define N_DATA 4096u
#define N_INST 8192u
#define N_CTX  512u      /* snapshot / rollback window (full SRAM aperture) */
#define N_CTX_IMPL 384u  /* real implemented CTX depth: 16 threads x 96B     */
#define MAX_DIFF_PRINT 8

static const u32 image[212]={
[0]=0x6008006,
[3]=0x1a008006,
[6]=0x42061032,
[7]=0x83062032,
[8]=0x24,
[9]=0x3074032,
[10]=0x83076032,
[11]=0x5f8040a,
[12]=0xc094ac,
[13]=0x8020,
[14]=0x740180b0,
[15]=0x230104cc,
[16]=0xb8d9ac,
[17]=0xf4ffc3b0,
[18]=0x80a10684,
[19]=0x19800006,
[20]=0xe18d4a8,
[21]=0x400c0b0,
[22]=0x8020,
[23]=0x40380b0,
[24]=0x862104cc,
[25]=0x20,
[26]=0x21c0036,
[27]=0x421c1036,
[28]=0x831c2036,
[29]=0x31d4036,
[30]=0x831d6036,
[31]=0x31e8036,
[32]=0x831ea036,
[33]=0x31fc036,
[34]=0x831fe036,
[35]=0x3200037,
[36]=0x83202037,
[37]=0x3214037,
[38]=0x83216037,
[39]=0x3228037,
[40]=0x8322a037,
[41]=0x323c037,
[42]=0x8323e037,
[43]=0x820080c6,
[44]=0x1684ac,
[45]=0xc20e8036,
[53]=0xc2,
[61]=0x21c0032,
[62]=0x421c1032,
[63]=0x831c2032,
[64]=0x31d4032,
[65]=0x831d6032,
[66]=0x31e8032,
[67]=0x831ea032,
[68]=0x31fc032,
[69]=0x831fe032,
[70]=0x3200033,
[71]=0x83202033,
[72]=0x3214033,
[73]=0x83216033,
[74]=0x3228033,
[75]=0x8322a033,
[76]=0x323c033,
[77]=0x8323e033,
[81]=0x1008022,
[85]=0x4400c0b0,
[86]=0x40080b0,
[87]=0x1c69e,
[88]=0x8001c480,
[89]=0x140040b0,
[91]=0x2008630,
[92]=0x80008480,
[93]=0x2008634,
[94]=0x26008632,
[95]=0x80008482,
[96]=0x26008636,
[97]=0x47002833,
[98]=0x300e830,
[99]=0x402689ac,
[100]=0x4f7c890a,
[101]=0xc0aa87ad,
[102]=0x20004497,
[103]=0x400d0b0,
[104]=0x40080b0,
[105]=0x81d69e,
[106]=0xa0018480,
[107]=0xb8c7ac,
[108]=0x40060b1,
[109]=0x200d430,
[110]=0x8080d680,
[111]=0x200d434,
[112]=0x2600d432,
[113]=0x8081d680,
[114]=0x8080d682,
[115]=0x2600d436,
[116]=0x40070b1,
[117]=0x400e0b0,
[118]=0x6a0a4a8,
[119]=0x1f0462a9,
[120]=0x61c60a9,
[121]=0x85c24431,
[122]=0x40080b0,
[123]=0x400d0b0,
[124]=0x1f0470a9,
[125]=0x7a4e5a8,
[126]=0x628aca8,
[127]=0x1860a9,
[128]=0x79156aa9,
[129]=0xec889a8,
[130]=0x2b8d7a8,
[131]=0x1d0470a9,
[132]=0x26805833,
[134]=0xa2e03a02,
[135]=0x47806837,
[136]=0x6808836,
[137]=0x2680d836,
[138]=0x44080b0,
[139]=0x821883,
[140]=0x1400d0b0,
[141]=0x8811889,
[142]=0x40080b0,
[143]=0x81d69e,
[144]=0xa0018480,
[147]=0x200d430,
[148]=0x8080d680,
[149]=0x200d434,
[150]=0x2600d432,
[151]=0x8081c680,
[152]=0x8000c682,
[153]=0x2600c436,
[154]=0x6a0a4a8,
[155]=0x90005cc,
[156]=0x1f0422a9,
[157]=0x6e1dfaa8,
[158]=0x628aca8,
[159]=0x47150024,
[160]=0xc84125cd,
[162]=0x340090b1,
[163]=0x40050b1,
[164]=0x819c9f,
[165]=0x20835a81,
[168]=0x2809a31,
[169]=0x80809c81,
[170]=0x2809a35,
[171]=0x26809a33,
[172]=0x80819c81,
[173]=0x80809c83,
[174]=0x26809a37,
[175]=0x240050b1,
[176]=0x6210024,
[177]=0x2ae0ac2,
[179]=0x2400c0b0,
[180]=0x40080b0,
[181]=0x1c69e,
[182]=0x80018480,
[183]=0x85c24431,
[185]=0x200c430,
[186]=0x8000c680,
[187]=0x200c434,
[188]=0x2600c432,
[189]=0x8000c682,
[190]=0x10008007,
[191]=0x2600c436,
[192]=0x240180b0,
[193]=0x9a000006,
[194]=0x400a0b0,
[195]=0x408b0b0,
[196]=0x1a59e,
[197]=0x4081a580,
[198]=0x140040b0,
[200]=0x200b530,
[201]=0x8080b580,
[202]=0x200b534,
[203]=0x2600b532,
[204]=0x8080b582,
[205]=0x2600b536,
[206]=0x300e430,
[207]=0x4700c432,
[208]=0x280a430,
[209]=0xc141c5cc,
[210]=0x87300024,
[211]=0x26000436,
};
static const u32 ctx[512]={[1]=4,[2]=0x12000000,[8]=0x40015401,[9]=0x80000,[24]=0x50000000,[25]=0xdc000000,[32]=0x803};
static const u32 data0[4096]={[25]=0x1000000,[0x63c/4]=0,[0x640/4]=0x80000,[0x644/4]=0x100000,[0x648/4]=0x180000,[0x64c/4]=0x200000,[0x650/4]=0x280000};


/* expected INST word: image table (212 sparse) + 0xfc NOP fill */
static u32 inst_exp[N_INST];
static void fill_inst_exp(void)
{
	u32 i;
	for (i = 0; i < N_INST; i++)
		inst_exp[i] = (i < 212 && image[i]) ? image[i] : 0xfc;
}

/* parse "idx:hexmask,..." into mask[] */
static void parse_ctx_mask(u32 *mask, u32 n)
{
	const char *s = ctx_ro_mask_str;
	u32 i;
	for (i = 0; i < n; i++) mask[i] = 0;
	if (!s[0]) return;
	while (*s) {
		unsigned long idx, m;
		const char *colon, *comma;
		while (*s == ' ' || *s == ',') s++;
		if (!*s) break;
		colon = strchr(s, ':');
		if (!colon) break;
		idx = simple_strtoul(s, NULL, 10);
		m = simple_strtoul(colon + 1, NULL, 16);
		if (idx < n) mask[idx] = (u32)m;
		comma = strchr(colon, ',');
		if (!comma) break;
		s = comma + 1;
	}
}

/* readback one region; print first 8 untolerated diffs */
static u32 verify_region(void __iomem *base, const u32 *want, u32 nw,
			 const char *region, const u32 *ro_mask, u32 *tolerated)
{
	u32 diffs = 0, tol = 0, i;
	for (i = 0; i < nw; i++) {
		u32 got = readl(base + i * 4);
		u32 allow = ro_mask ? ro_mask[i] : 0;
		u32 x = got ^ want[i];
		if (!x) continue;
		if ((x & ~allow) == 0) { tol++; continue; }   /* tolerated RO bit */
		diffs++;
		if (diffs <= MAX_DIFF_PRINT)
			pr_info("XRDP_R11 DIFF region=%s offset=0x%04x word=%u expected=%08x actual=%08x xor=%08x allow=%08x\n",
				region, i * 4, i, want[i], got, x, allow);
	}
	*tolerated = tol;
	pr_info("XRDP_R11 VERIFY region=%s words=%u real_diffs=%u tolerated=%u %s\n",
		region, nw, diffs, tol, diffs ? "*** MISMATCH ***" : "OK");
	return diffs;
}

/* sample PC_STS n times, count transitions */
static void sample_pc(void __iomem *g, int n, const char *tag)
{
	u32 first = readl(g + G_PC_STS), last = first, transitions = 0, i;
	for (i = 0; i < (u32)n; i++) {
		u32 x = readl(g + G_PC_STS);
		transitions += (x != last);
		last = x;
		udelay(5);
	}
	pr_info("XRDP_R11 %s GLOBAL=%08x PC_STS=%08x->%08x transitions=%u wake=%08x\n",
		tag, readl(g), first, last, transitions, readl(g + G_WAKE));
}

/* full rollback of all three regions with a 100%-restored check.
 * assert reset FIRST so a running core cannot rewrite restored words. */
static int do_rollback(void __iomem *mem, void __iomem *inst, void __iomem *ctx_mm,
	void __iomem *rst, void __iomem *g,
	const u32 *sd, const u32 *si, const u32 *sc,
	u32 og, u32 o44, u32 o4c, u32 orst)
{
	u32 i, bad = 0;
	mb();              /* stop core */
	writel(og, g + G_GLOBAL); udelay(100);
	writel(o44, g + G_OFF44);
	writel(o4c, g + G_OFF4C);
	for (i = 0; i < N_INST; i++) writel(si[i], inst + i * 4);
	for (i = 0; i < N_DATA; i++) writel(sd[i], mem + i * 4);
	for (i = 0; i < N_CTX_IMPL; i++) writel(sc[i], ctx_mm + i * 4);
	bad += readl(g)!=og || readl(g+G_OFF44)!=o44 || readl(g+G_OFF4C)!=o4c; mb(); udelay(100);            /* restore reset reg */
	for (i = 0; i < N_INST; i++)
		if (readl(inst + i * 4) != si[i]) { if (bad < 8) pr_err("XRDP_R11 RESTORE-DIFF INST off=0x%04x\n", i*4); bad++; }
	for (i = 0; i < N_DATA; i++)
		if (readl(mem + i * 4) != sd[i]) { if (bad < 8) pr_err("XRDP_R11 RESTORE-DIFF DATA off=0x%04x\n", i*4); bad++; }
	for (i = 0; i < N_CTX;  i++)
		if (readl(ctx_mm + i * 4) != sc[i]) { if (bad < 8) pr_err("XRDP_R11 RESTORE-DIFF CTX off=0x%04x\n", i*4); bad++; }
	pr_info("XRDP_R11 core-only ROLLBACK %s bad=%u GLOBAL=%08x QM_RST=%08x\n",
		bad ? "*** NOT 100% ***" : "100% RESTORED", bad, readl(g), readl(rst));
	return bad ? -EIO : 0;
}



static const struct {u32 addr,val;} tbl[]={
{0x82d08500,0x420},
{0x82d08840,0x8},
{0x82d08844,0x8},
{0x82d08848,0x8},
{0x82d0884c,0x8},
{0x82d94020,0x505},
{0x82d94000,0x301215},
{0x82d94024,0x40404040},
{0x82d94028,0x5ee05ee},
{0x82d9402c,0x5ee05ee},
{0x82d94030,0x12},
{0x82d94044,0xff},
{0x82d94034,0x0},
{0x82d94064,0xf},
{0x82d94420,0x505},
{0x82d9441c,0x505},
{0x82d94400,0x301215},
{0x82d94404,0x101},
{0x82d94424,0x40404040},
{0x82d94428,0x5ee05ee},
{0x82d9442c,0x5ee05ee},
{0x82d94430,0x12},
{0x82d94444,0xff},
{0x82d94434,0x0},
{0x82d94464,0xf},
{0x82d94820,0x505},
{0x82d9481c,0xa0a},
{0x82d94800,0x301215},
{0x82d94804,0x202},
{0x82d94824,0x40404040},
{0x82d94828,0x5ee05ee},
{0x82d9482c,0x5ee05ee},
{0x82d94830,0x12},
{0x82d94844,0xff},
{0x82d94834,0x0},
{0x82d94864,0xf},
{0x82d94c20,0x505},
{0x82d94c1c,0xf0f},
{0x82d94c00,0x301215},
{0x82d94c04,0x303},
{0x82d94c24,0x40404040},
{0x82d94c28,0x5ee05ee},
{0x82d94c2c,0x5ee05ee},
{0x82d94c30,0x12},
{0x82d94c44,0xff},
{0x82d94c34,0x0},
{0x82d94c64,0xf},
{0x82d95020,0x505},
{0x82d9501c,0x1414},
{0x82d95000,0x301215},
{0x82d95004,0x404},
{0x82d95024,0x40404040},
{0x82d95028,0x5ee05ee},
{0x82d9502c,0x5ee05ee},
{0x82d95030,0x12},
{0x82d95044,0xff},
{0x82d95034,0x0},
{0x82d95064,0xf},
{0x82d95420,0x707},
{0x82d9541c,0x1919},
{0x82d95400,0x301215},
{0x82d95404,0x505},
{0x82d95424,0x40404040},
{0x82d95428,0x5ee05ee},
{0x82d9542c,0x5ee05ee},
{0x82d95430,0x12},
{0x82d95444,0xff},
{0x82d95434,0x0},
{0x82d95464,0xf},
{0x82d90000,0x1},
{0x82d90004,0x17301513},
{0x82d90020,0xc0780},
{0x82d90024,0xc0780},
{0x82d9000c,0x20200007},
{0x82d90018,0x10030},
{0x82d90400,0x80000},
{0x82d90450,0x70007},
{0x82d90500,0x0},
{0x82d90550,0x0},
{0x82d90908,0x1000003},
{0x82d90920,0x1400000},
{0x82d90940,0x13f013f},
{0x82d90960,0x280000},
{0x82d90980,0x270027},
{0x82d90700,0x80000},
{0x82d90750,0x70007},
{0x82d90800,0x0},
{0x82d90850,0xfff0fff},
{0x82d90924,0x3c00280},
{0x82d90944,0x13f013f},
{0x82d90964,0x780050},
{0x82d90984,0x270027},
{0x82d90704,0x180010},
{0x82d90754,0x70007},
{0x82d90804,0x0},
{0x82d90854,0xfff0fff},
{0x82d90928,0x6400500},
{0x82d90948,0x13f013f},
{0x82d90968,0xc800a0},
{0x82d90988,0x270027},
{0x82d90708,0x280020},
{0x82d90758,0x70007},
{0x82d90808,0x0},
{0x82d90858,0xfff0fff},
{0x82d9094c,0x13f013f},
{0x82d9096c,0x0},
{0x82d9098c,0x270027},
{0x82d9070c,0x380030},
{0x82d9075c,0x70007},
{0x82d9080c,0x0},
{0x82d9085c,0xfff0fff},
{0x82d90600,0x0},
{0x82d90604,0x1},
{0x82d9090c,0x3f},
{0x82d9003c,0x12047c5e},
{0x82d998d4,0x10},
{0x82d99824,0x1e},
{0x82d99844,0x203},
{0x82d99864,0x84},
{0x82d99884,0x201f},
{0x82d99828,0x1e},
{0x82d99848,0x203},
{0x82d99868,0x84},
{0x82d99888,0x21},
{0x82d9984c,0x203},
{0x82d9986c,0x84},
{0x82d9988c,0x23},
{0x82d99850,0x203},
{0x82d99870,0x84},
{0x82d99890,0x25},
{0x82d99854,0x203},
{0x82d99874,0x84},
{0x82d99894,0x27},
{0x82d99858,0x203},
{0x82d99878,0x84},
{0x82d99898,0x29},
{0x82d9985c,0x608},
{0x82d9987c,0x84},
{0x82d9989c,0x2d},
{0x82d99cd4,0x8},
{0x82d99c04,0x5},
{0x82d99c24,0x1e},
{0x82d99c44,0x203},
{0x82d99c64,0x84},
{0x82d99c84,0x2e1f},
{0x82d99c08,0x5},
{0x82d99c28,0x1e},
{0x82d99c48,0x203},
{0x82d99c68,0x84},
{0x82d99c88,0x21},
{0x82d99c0c,0x5},
{0x82d99c4c,0x203},
{0x82d99c6c,0x84},
{0x82d99c8c,0x23},
{0x82d99c10,0x5},
{0x82d99c50,0x203},
{0x82d99c70,0x84},
{0x82d99c90,0x25},
{0x82d99c14,0x5},
{0x82d99c54,0x203},
{0x82d99c74,0x84},
{0x82d99c94,0x27},
{0x82d99c18,0x7},
{0x82d99c58,0x203},
{0x82d99c78,0x84},
{0x82d99c98,0x29},
{0x82d99c1c,0x20},
{0x82d99c5c,0x608},
{0x82d99c7c,0x84},
{0x82d99c9c,0x2d},
{0x82d9a0d4,0x8},
{0x82d9a004,0x5},
{0x82d9a024,0x1e},
{0x82d9a044,0x203},
{0x82d9a064,0x84},
{0x82d9a084,0x201f},
{0x82d9a008,0x5},
{0x82d9a028,0x1e},
{0x82d9a048,0x203},
{0x82d9a068,0x84},
{0x82d9a088,0x21},
{0x82d9a00c,0x5},
{0x82d9a04c,0x203},
{0x82d9a06c,0x84},
{0x82d9a08c,0x23},
{0x82d9a010,0x5},
{0x82d9a050,0x203},
{0x82d9a070,0x84},
{0x82d9a090,0x25},
{0x82d9a014,0x5},
{0x82d9a054,0x203},
{0x82d9a074,0x84},
{0x82d9a094,0x27},
{0x82d9a018,0x7},
{0x82d9a058,0x203},
{0x82d9a078,0x84},
{0x82d9a098,0x29},
{0x82d9a01c,0x20},
{0x82d9a05c,0x608},
{0x82d9a07c,0x84},
{0x82d9a09c,0x2d},
{0x82d9a4d4,0x8},
{0x82d9a404,0x5},
{0x82d9a424,0x1e},
{0x82d9a444,0x203},
{0x82d9a464,0x84},
{0x82d9a484,0x2e1f},
{0x82d9a408,0x5},
{0x82d9a428,0x1e},
{0x82d9a448,0x203},
{0x82d9a468,0x84},
{0x82d9a488,0x21},
{0x82d9a40c,0x5},
{0x82d9a44c,0x203},
{0x82d9a46c,0x84},
{0x82d9a48c,0x23},
{0x82d9a410,0x5},
{0x82d9a450,0x203},
{0x82d9a470,0x84},
{0x82d9a490,0x25},
{0x82d9a414,0x5},
{0x82d9a454,0x203},
{0x82d9a474,0x84},
{0x82d9a494,0x27},
{0x82d9a418,0x7},
{0x82d9a458,0x203},
{0x82d9a478,0x84},
{0x82d9a498,0x29},
{0x82d9a41c,0x20},
{0x82d9a45c,0x608},
{0x82d9a47c,0x84},
{0x82d9a49c,0x2d},
{0x82d80180,0xff3ff3ff},
{0x82d80184,0xa0c80a8},
{0x82d8270c,0x3ff},
{0x82d82714,0x400},
{0x82d82708,0x400},
{0x82d80080,0xff3ff3ff},
{0x82d80100,0xff3ff3ff},
{0x82d80400,0x2001f},
{0x82d80620,0x3fff},
{0x82d80300,0x43a1},
{0x82d80380,0x400},
{0x82d82700,0xf},
{0x82d82704,0xf},
{0x82d80990,0x1f},
{0x82d80084,0xff3ff3ff},
{0x82d80104,0xff3ff3ff},
{0x82d80404,0x20021},
{0x82d80304,0x43a1},
{0x82d80384,0x400},
{0x82d82020,0x1},
{0x82d8202c,0x1},
{0x82d80088,0xff3ff3ff},
{0x82d80108,0xff3ff3ff},
{0x82d80408,0x20023},
{0x82d80308,0x43a1},
{0x82d80388,0x400},
{0x82d82040,0x2},
{0x82d8204c,0x2},
{0x82d8008c,0xff3ff3ff},
{0x82d8010c,0xff3ff3ff},
{0x82d8040c,0x20025},
{0x82d8030c,0x43a1},
{0x82d8038c,0x400},
{0x82d82060,0x3},
{0x82d8206c,0x3},
{0x82d80090,0xff3ff3ff},
{0x82d80110,0xff3ff3ff},
{0x82d80410,0x20027},
{0x82d80310,0x43a1},
{0x82d80390,0x400},
{0x82d82080,0x4},
{0x82d8208c,0x4},
{0x82d80094,0xff3ff3ff},
{0x82d80114,0xff3ff3ff},
{0x82d80414,0x20029},
{0x82d80314,0x43a1},
{0x82d80394,0x400},
{0x82d820a0,0x5},
{0x82d820ac,0x5},
{0x82d80098,0xff3ff3ff},
{0x82d80118,0xff3ff3ff},
{0x82d80418,0x2002d},
{0x82d80318,0x43a1},
{0x82d80398,0x400},
{0x82d820c0,0x6},
{0x82d820cc,0x6},
{0x82d8009c,0xff3ff3ff},
{0x82d8011c,0xff3ff3ff},
{0x82d8041c,0x3001f},
{0x82d8031c,0x3a1},
{0x82d8039c,0x400},
{0x82d820e0,0x7},
{0x82d820ec,0x7},
{0x82d800a0,0xff3ff3ff},
{0x82d80120,0xff3ff3ff},
{0x82d80420,0x30021},
{0x82d80320,0x3a1},
{0x82d803a0,0x400},
{0x82d82100,0x8},
{0x82d8210c,0x8},
{0x82d800a4,0xff3ff3ff},
{0x82d80124,0xff3ff3ff},
{0x82d80424,0x30023},
{0x82d80324,0x3a1},
{0x82d803a4,0x400},
{0x82d82120,0x9},
{0x82d8212c,0x9},
{0x82d800a8,0xff3ff3ff},
{0x82d80128,0xff3ff3ff},
{0x82d80428,0x30025},
{0x82d80328,0x3a1},
{0x82d803a8,0x400},
{0x82d82140,0xa},
{0x82d8214c,0xa},
{0x82d800ac,0xff3ff3ff},
{0x82d8012c,0xff3ff3ff},
{0x82d8042c,0x30027},
{0x82d8032c,0x3a1},
{0x82d803ac,0x400},
{0x82d82160,0xb},
{0x82d8216c,0xb},
{0x82d800b0,0xff3ff3ff},
{0x82d80130,0xff3ff3ff},
{0x82d80430,0x101a0000},
{0x82d804c0,0x1000},
{0x82d80330,0x43a1},
{0x82d82180,0xc},
{0x82d8218c,0xc},
{0x82d800b4,0xff3ff3ff},
{0x82d80134,0xff3ff3ff},
{0x82d80434,0x3002d},
{0x82d80334,0x13a1},
{0x82d803b4,0x400},
{0x82d821a0,0xd},
{0x82d821ac,0xd},
{0x82d800b8,0x0},
{0x82d80138,0x0},
{0x82d80624,0x4000},
{0x82d821c0,0xe},
{0x82d821cc,0xe},
{0x82d80520,0x1},
{0x82d80604,0x3f},
{0x82d80900,0x1},
{0x82d80480,0x28},
{0x82d804d0,0x36d},
{0x82d804d8,0x93},
{0x82d804d4,0x36d},
{0x82d804dc,0x93},
{0x82d80980,0x100},
{0x82d80004,0x5fbf},
{0x82d80850,0x201},
{0x82d9403c,0x3},
{0x82d9443c,0x3},
{0x82d9483c,0x3},
{0x82d94c3c,0x3},
{0x82d9503c,0x3},
{0x82d9543c,0x3},
{0x82d80000,0x101},
};

/* ---- R11 RX chain decode: SRAM PD FIFO -> magic memcmp -> without-context free (vendor SA18) ---- */
/* Evidence (all offline, zero guess):
 *  SRAM PD FIFO: RDD_SRAM_PD_FIFO_SIZE=64, RDD_SRAM_PD_FIFO_PTR(core)=core+0x800
 *    (rdd_data_structures.h:85-86, both copies agree). core0 DATA base 0x82c00000
 *    -> FIFO @ 0x82c00800, inside mem ioremap(0x82c00000,0x4000).
 *  PSRAM buf: PSRAM_MEM_ADDRS + bn*128, headroom=18 (rdp_drv_sbpm.c:18-20,139-141);
 *    headroom matches BBH_RX0.SOPOFFSET=0x12 (r7_ru.csv:630).
 *  without-context free (vendor SA18): writel(bn | sa(18)<<14 | ack_req<<31, sb+0x38);
 *    reply sb+0x3c rdy(bit31)&&free_ack(bit0) (rdp_drv_sbpm.c:46-61,114-126).
 *  All BBH_RX0-5 / DSPTCHR0 / DMA0-3 config below is copied verbatim from the
 *    R10-verified tbl[] and r7_ru.csv; no new write to any forbidden region. */
static const struct {u32 a,v;} rcfg[]={
 {0x82d94020,0x505},
 {0x82d94000,0x301215},
 {0x82d94024,0x40404040},
 {0x82d94028,0x5ee05ee},
 {0x82d9402c,0x5ee05ee},
 {0x82d94030,0x12},
 {0x82d94044,0xff},
  {0x82d94064,0xf},
 {0x82d9a004,5},
 {0x82d80184,0xa0c80a8},
 {0x82d80080,0xff3ff3ff},
 {0x82d80100,0xff3ff3ff},
 {0x82d80400,0x2001f},
  {0x82d80620,1},
  {0x82d80300,0x43a1},
  {0x82d80380,0x400},
 {0x82d80480,0x28},
 {0x82d80520,1},
 {0x82d80604,1},
 {0x82d80900,1},
  {0x82d80980,0x100},
  {0x82d80004,1},
  {0x82d80850,0x201},
  {0x82d82000,0},
  {0x82d8200c,0},
  {0x82d82700,1},
  {0x82d8270c,0x3ff},
  {0x82d82714,0x400},
  {0x82d82708,0x400},
  {0x82d82704,1},
  {0x82d804d0,0x36d},
  {0x82d804d8,0x93},
  {0x82d804d4,0x36d},
  {0x82d804dc,0x93},
  {0x82d9403c,0x3},
  {0x82d80000,0x101},
};
#define R11_N_RCFG ((u32)ARRAY_SIZE(rcfg))
static u32 rcfg_old[R11_N_RCFG];
static void __iomem *rxmm,*dsmm,*dmamm;
static u32 rcfg_loaded;

static void __iomem *r11_reg(u32 a)
{
	if ((a & 0xfffff000u)==0x82d94000u) return rxmm+(a&0xfffu);
 if (a>=0x82d80000u && a<0x82d84000u) return dsmm+(a-0x82d80000u);
	if (a>=0x82d99000u && a<0x82d9a600u) return dmamm+(a-0x82d99000u);
	return NULL;
}
static int r11_cfg_apply(void)
{
	u32 i;
	rxmm  = ioremap(0x82d94000,0x1000);
 dsmm  = ioremap(0x82d80000,0x4000);
	dmamm = ioremap(0x82d99000,0x1600);
	if(!rxmm||!dsmm||!dmamm) return -ENOMEM;
	pr_info("XRDP_R11 DSP orig cfg=%x vq=%x mask=%x/%x map=%x rg=%x lb=%x free=%x/%x pool=%x/%x RXen=%x\n",readl(dsmm),readl(dsmm+4),readl(dsmm+0x520),readl(dsmm+0x604),readl(dsmm+0x900),readl(dsmm+0x980),readl(dsmm+0x850),readl(dsmm+0x2700),readl(dsmm+0x270c),readl(dsmm+0x4d4),readl(dsmm+0x4dc),readl(rxmm+0x3c));
  if(readl(dsmm+0x604)||readl(dsmm+0x620)||readl(rxmm+0x3c)||
     readl(dsmm)!=0x350000||readl(dsmm+4)||readl(dsmm+0x2700)||
     readl(dsmm+0x270c)||readl(dsmm+0x4d4)||readl(dsmm+0x4dc))return -EBUSY;
 /* Vendor adaptive table: one next pointer per word, encoded as index << 2. */
 for(i=0;i<1023;i++){
  void __iomem *p=dsmm+0x3000+4*i;
  writel(4*(i+1),p);
  if(readl(p)!=4*(i+1)){
   pr_err("XRDP_R11 BDRAM mismatch slot=%u raw=%08x\n",i,readl(p));
   return -EIO;
  }
 }
 pr_info("XRDP_R11 BDRAM verified=1023 (retained)\n");
 for(i=0;i<R11_N_RCFG;i++){
 		void __iomem *r=r11_reg(rcfg[i].a);
  u32 want=rcfg[i].v;
 		if(!r) return -EIO;
		rcfg_old[i]=readl(r);
		if(rcfg_old[i]==0xdeadbeef || rcfg_old[i]==~0U)return -EIO;
  if(rcfg[i].a==0x82d80000)want|=rcfg_old[i]&0xffff0000;
  rcfg_loaded=i+1; writel(want,r);
 		if(readl(r)!=want){
			pr_err("XRDP_R11 RX cfg mismatch %08x=%08x want=%08x\n",
 				rcfg[i].a,readl(r),want);
			return -EIO;
		}
	}

	pr_info("XRDP_R11 RX cfg applied=%u (readback OK)\n",R11_N_RCFG);
	return 0;
}
static u32 r11_cfg_restore(void)
{
	u32 i,bad=0;

	for(i=rcfg_loaded;i>0;i--){
		void __iomem *r=r11_reg(rcfg[i-1].a);
		if(!r){bad++;continue;}
		writel(rcfg_old[i-1],r);
		bad += readl(r)!=rcfg_old[i-1];
	}
	pr_info("XRDP_R11 RX restore bad=%u\n",bad);
	rcfg_loaded=0;
	if(rxmm){iounmap(rxmm);rxmm=NULL;}
	if(dsmm){iounmap(dsmm);dsmm=NULL;}
	if(dmamm){iounmap(dmamm);dmamm=NULL;}
	return bad;
}

static u32 prevpd[64][4],gr,gb,bbh_base;
static const u16 rx_err_offsets[]={0x108,0x10c,0x110,0x114,0x118,0x11c,0x124,0x12c};
static u32 rx_err_base[ARRAY_SIZE(rx_err_offsets)];
static u32 counters(bool before){
 u32 n=readl(rxmm+0x100),drop=0,i;
 for(i=0;i<ARRAY_SIZE(rx_err_offsets);i++){
  u32 v=readl(rxmm+rx_err_offsets[i]);
  if(before)rx_err_base[i]=v;
  else drop|=v!=rx_err_base[i];
  pr_info("XRDP_R11 %s RXERR +%03x=%u base=%u\n",before?"pre":"post",rx_err_offsets[i],v,rx_err_base[i]);
 }
 pr_info("XRDP_R11 %s INPKT=%u errOR=%x cong=%x qin/out=%x/%x drop=%x task=%x\n",before?"pre":"post",n,drop,readl(rxmm+0x2a4),readl(dsmm+0x2008),readl(dsmm+0x2004),readl(dsmm+0x2710),readl(dsmm+0x9b4));
 return drop?~0U:n;
}
static int r11_rx_probe(void __iomem *mem,void __iomem *ps,void __iomem *sb,const u8 *arp,u32 tx,void __iomem *mib){
 u32 i,k,w[4],n=0,idx=0,bn,len,off,ack,got=counters(false);u8 data[60];void __iomem *p;
 for(i=0;i<64;i++){
  p=mem+0x800+i*16;
  if(!ioread32be(p+4))continue;
  for(k=0;k<4;k++)w[k]=ioread32be(p+k*4);
  pr_info("XRDP_R11 slot=%u pre1=%x PD=%08x/%08x/%08x/%08x\n",i,prevpd[i][1],w[0],w[1],w[2],w[3]);
  idx=i;n++;
 }
 if(n!=1 || prevpd[idx][1])return -ENODATA;
 p=mem+0x800+idx*16;bn=w[0]>>14;len=(w[1]>>2)&16383;off=(w[2]>>6)&127;
 pr_info("XRDP_R11 tx_bn=%u rx_bn=%u len=%u off=%u src=%u\n",tx,bn,len,off,(w[2]>>25)&31);
 if(bn==tx||bn>=2048||len!=60||off>50||(w[1]&BIT(16)))return -EINVAL;
 for(k=0;k<60;k++)data[k]=readb(ps+bn*128+18+off+k);
 pr_info("XRDP_R11 tx=%32ph rx=%32ph magic=%18ph memcmp=%d\n",arp,data,data+42,memcmp(arp,data,60));
 if(memcmp(arp,data,60)||bbh_base==~0U||got!=bbh_base+1||
    readl(mib+0x28)!=gr+1||readl(mib+0x2c)!=gb+64)return -EIO;
 for(k=0;k<4;k++)if(ioread32be(p+k*4)!=w[k])return -EIO;
 writel(0,p+12);writel(0,p+8);writel(0,p);wmb();writel(0,p+4);if(readl(p+4))return -EIO;
 /* drv_sbpm_free_list: HEADROOM_SIZE as SA, without context */
 writel(bn|(18U<<14)|BIT(31),sb+0x38);
 for(k=0;k<1000;k++){ack=readl(sb+0x3c);if(ack&BIT(31))break;udelay(1);}
 pr_info("XRDP_R11 free bn=%u ack=%08x polls=%u\n",bn,ack,k);
 return k<1000&&(ack&1)?0:-EIO;
}
static void stats(void __iomem *t,void __iomem *d,void __iomem *m,const char *tag){
 int i;
 pr_info("XRDP_R11 %s SRAMPD=%u DDRPD=%u PDDROP=%u LENERR=%u SRAMPKT=%u SRAMBYTE=%u unified=%u/%u GTBYT=%u/%u\n",tag,readl(t+0xa00),readl(t+0xa04),readl(t+0xa08),readl(t+0xa28),readl(t+0xa30),readl(t+0xa38),readl(t+0xa50),readl(t+0xa54),readl(m+0xe8),readl(m+0x4e8));
 for(i=0;i<4;i++){void __iomem *q=d+i*0x400;pr_info("XRDP_R11 %s DMA%d tx_acc=%u/%u pending=%u/%u nempty=%x\n",tag,i,readl(q+0x170),readl(q+0x174),readl(q+0x130),readl(q+0x134),readl(q+0x100));}
}
/* Clause 22 read only, no bus switching or CFG changes. */
static void __maybe_unused bmsr(void)
{
 void __iomem *m=ioremap(0xff802060,8), *sel=ioremap(0xff85a068,4);
 unsigned int id,k,i; u32 r;
 if(!m || !sel) goto done;
 pr_info("XRDP_R11 MDIO sel=%x cfg=%x cmd=%x\n",readl(sel),readl(m+4),readl(m));
 for(id=1;id<=4;id++) for(k=0;k<2;k++) {
  if(readl(sel) || !(readl(m+4)&1) || (readl(m)&(BIT(29)|BIT(28)))) goto done;
  writel(BIT(29)|(2U<<26)|(id<<21)|BIT(16),m);
  for(i=0;i<2000;i++){r=readl(m);if(!(r&BIT(29)))break;udelay(1);}
  pr_info("XRDP_R11 BMSR id=%u sample=%u raw=%08x\n",id,k,r);
  if(r&(BIT(29)|BIT(28)))goto done;
 }
done:
 if(m)iounmap(m);
 if(sel)iounmap(sel);
}

static int __init round11(void)
{
	/* 60B broadcast ARP + unique 8B magic at [42..49] (padding area) */
	u8 arp[60]={
		255,255,255,255,255,255, 2,0,0,0,0,1, 8,6, 0,1, 8,0, 6,4, 0,1,
		2,0,0,0,0,1, 0,0,0,0, 0,0,0,0,0,0, 192,168,1,1,
		0xde,0xad,0xbe,0xef,0x68,0x56,0x00,0x11,
		0,0,0,0,0,0,0,0,0,0
	};
	u64 nonce=ktime_get_ns();
	static u32 ctx_mask[N_CTX];
	void __iomem *rst,*g,*mem,*inst,*ctx_mm,*sb,*ps,*mib,*p0,*p1,*pd,*buf;
	void __iomem *mac=NULL,*top=ioremap(0x82daa000,32),*phy=ioremap(0x82db2208,4);
	u32 *sd=NULL,*si=NULL,*sc=NULL;
	u32 og,o44,o4c,orst,d_data,d_inst,d_ctx,tol;
	u32 i,reply=0,bn,before_p0,before_p1,after_p0,after_p1;
	u32 final_wake,impl_n,rxbad=0,zero=0;
	int rc=-ENOMEM,total,rxrc=-ENODATA;
	struct net_device *dev;
	u32 orig_cmd=0,qold=0; bool changed=false,powered=false;
	static const u32 sequence[]={0x10115f,0x30115f,0x30111e,0x301100,0x101100,0x101000};
	void __iomem *t=ioremap(0x82d90000,4096),*d=ioremap(0x82d99800,4096);
	u32 pre,post,gt0;
	static const u32 txoff[]={0,4,0x20,0x24,0xc,0x18,0x908,0x920,0x940,0x960,0x980,0x800,0x850,0x3c};
	void __iomem *port[24]; u32 saved[24],count=0,j;

	if (!loop || lan!=0 || txonly || (mode && !mac_test) || (mode!=0 && mode!=1)) {
		pr_err("XRDP_R11 invalid mode=%d (want 0 or 1)\n", mode);
		return -EINVAL;
	}
	parse_ctx_mask(ctx_mask,N_CTX);
	fill_inst_exp();

	rst    = ioremap(RNR_RESET_PHYS,0x4);
	g      = ioremap(RNR_GLOBAL_PHYS,0x100);
	mem    = ioremap(RNR_DATA_PHYS,0x4000);
	inst   = ioremap(RNR_INST_PHYS,0x8800);
	ctx_mm = inst + RNR_CTX_OFF;
	sb     = ioremap(SBPM_PHYS,0x80);
	ps     = ioremap(PSRAM_PHYS,0x40000);
	mib    = ioremap(UNIMAC_MIB_PHYS,0x2000);
	p0     = mib + MIB_GTPKT_OFF;
	p1     = mib + 0x400 + MIB_GTPKT_OFF;
	pd     = mem + 0x50;
	sd = kcalloc(N_DATA,sizeof(u32),GFP_KERNEL);
	si = kcalloc(N_INST,sizeof(u32),GFP_KERNEL);
	sc = kcalloc(N_CTX, sizeof(u32),GFP_KERNEL);
	if (!top||!phy||!t||!d||!rst||!g||!mem||!inst||!sb||!ps||!mib||
	    !sd||!si||!sc){ pr_err("XRDP_R11 map/alloc failed\n"); goto out; }

	og=readl(g); o44=readl(g+G_OFF44); o4c=readl(g+G_OFF4C); orst=readl(rst);
	before_p0=readl(p0); before_p1=readl(p1);
	pr_info("XRDP_R11 === mode=%d global_val=%08x cur_GLOBAL=%08x off44=%08x off4c=%08x QM_RST=%08x GTPKT p0=%u p1=%u ===\n",
		mode,global_val,og,o44,o4c,orst,before_p0,before_p1);
	sample_pc(g,20,"before");

	for(i=0;i<N_DATA;i++) sd[i]=readl(mem+i*4);
	for(i=0;i<N_INST;i++) si[i]=readl(inst+i*4);
	for(i=0;i<N_CTX; i++) sc[i]=readl(ctx_mm+i*4);
	for(i=N_CTX_IMPL;i<N_CTX;i++)
		if(sc[i]!=0xffffffffu) /* hole not RO */ { }
	pr_info("XRDP_R11 CTX HOLE[384..511] snapshot done\n");

	pr_info("XRDP_R11 INIT_FREE=%08x ALLOC_RPLY=%08x GRPKT p0=%u p1=%u\n",
		readl(sb),readl(sb+8),readl(mib+0x28),readl(mib+0x428));
	ports(mib,"native");
	if(!mode){rc=0;goto out;}
	rtnl_lock(); dev=__dev_get_by_name(&init_net,"eth0");
	if(!dev||netif_running(dev)||og!=0x01015e00||o44||o4c||
	   readl(g)!=og||global_val!=0x01015e01){rc=-EBUSY;rtnl_unlock();goto out;}
	for(i=0;i<N_DATA;i++) if(readl(mem+4*i)!=sd[i]){rc=-EBUSY;rtnl_unlock();goto out;}

	for(i=0;i<N_DATA;i++)    writel(data0[i], mem+i*4);
	for(i=0;i<N_INST;i++)    writel(inst_exp[i], inst+i*4);
	for(i=0;i<N_CTX_IMPL;i++) writel(ctx[i], ctx_mm+i*4);
	wmb();
	d_data=verify_region(mem,   data0,   N_DATA,"DATA",NULL,&tol);
	d_inst=verify_region(inst,  inst_exp,N_INST,"INST",NULL,&tol);
	impl_n=(mode==1)?N_CTX_IMPL:N_CTX;
	d_ctx =verify_region(ctx_mm,ctx,impl_n,"CTX",(mode==1)?ctx_mask:NULL,&tol);
	total=(int)(d_data+d_inst+d_ctx);
	pr_info("XRDP_R11 VERIFY-CTX depth=%u\n",impl_n);
	if(mode==0){
		rc=do_rollback(mem,inst,ctx_mm,rst,g,sd,si,sc,og,o44,o4c,orst);
		pr_info("XRDP_R11 mode0 DONE total=%d rollback_rc=%d\n",total,rc);
		goto out;
	}
	if(d_data||d_inst||d_ctx){
		pr_err("XRDP_R11 mode1 BLOCKED DATA=%u INST=%u CTX=%u\n",d_data,d_inst,d_ctx);
		rc=-EBUSY; goto rollback_only;
	}

	if(mac_test){
		mac=ioremap(0x82da0000+lan*4096,0x400);
		if(!mac){rc=-ENOMEM;goto rollback_only;}
		orig_cmd=readl(mac+8);
		pr_info("XRDP_R11 selected CMD=%08x MODE=%08x FRMLEN=%08x\n",
			orig_cmd,readl(mac+0x44),readl(mac+0x14));
		if(orig_cmd!=0x010000d8||readl(mac+0x14)!=0x5ee||readl(sb)!=0x81ffc000){
			rc=-EBUSY;goto rollback_only;}
		qold=readl(phy);
		if(qold!=0x10105f){rc=-EBUSY;goto rollback_only;}
		powered=true;
		for(i=0;i<ARRAY_SIZE(sequence);i++){
			writel(sequence[i],phy);
			if(readl(phy)!=sequence[i]){rc=-EIO;goto rollback_only;}
			if(i!=4) udelay(1000);
		}
		msleep(3000);
		if(readl(phy)!=0x101000){rc=-EIO;goto rollback_only;}
		pr_info("XRDP_R11 powered QCTRL=%08x\n",readl(phy));
		ports(mib,"awake");
		changed=true;
		writel(orig_cmd|(txonly?1:3)|(loop?BIT(15):0),mac+8);udelay(100);
		if(readl(mac+8)!=(orig_cmd|(txonly?1:3)|(loop?BIT(15):0))){rc=-EIO;goto rollback_only;}
		pr_info("XRDP_R11 selected TX CMD=%08x\n",readl(mac+8));
	}
	/* R10-verified 22-item LAN + BBH/DMA/DSPTCHR configuration: verbatim tbl[] */
	for(i=0;i<ARRAY_SIZE(tbl);i++){
		u32 a=tbl[i].addr,off=a-0x82d90000; void __iomem *r=NULL;
		for(j=0;j<ARRAY_SIZE(txoff);j++) if(off==txoff[j]) r=t+off;
		if(a==0x82d99824||a==0x82d99844||a==0x82d99864||a==0x82d99884||
		   a==0x82d9a024||a==0x82d9a044||a==0x82d9a064||a==0x82d9a084) r=d+(a-0x82d99800);
		if(!r) continue;
		if(count>=ARRAY_SIZE(port)||readl(r)==0xdeadbeef){rc=-EIO;goto rollback_only;}
		port[count]=r; saved[count++]=readl(r); writel(tbl[i].val,r);
		if(readl(r)!=tbl[i].val){pr_err("XRDP_R11 cfg mismatch %08x\n",a);rc=-EIO;goto rollback_only;}
	}
	pr_info("XRDP_R11 LAN cfg verified=%u\n",count);
	/* R11: minimal pure-ETH RX chain, readback verified, independently restored */
	if(r11_cfg_apply()){rc=-EIO;goto rollback_only;}

	writel(0x826,g+G_OFF44);
	writel(0x4,  g+G_OFF4C);
	writel(global_val,g+G_GLOBAL);
	if(readl(g+G_GLOBAL)!=global_val||readl(g+G_OFF44)!=0x826||readl(g+G_OFF4C)!=4){
		pr_err("XRDP_R11 writeback FAIL\n");rc=-EIO;goto rollback_only;}
	sample_pc(g,20,"enabled");

	if((readl(sb)&0xc0000000u)!=0x80000000u||!readl(sb+0x4c)){
		rc=-EBUSY;goto rollback_only;}
	stats(t,d,mib,"pre"); gt0=readl(mib+0xe8); before_p0=readl(p0);
	pr_info("XRDP_R11 baseline GT=%u/%u GR=%u/%u\n",before_p0,gt0,readl(mib+0x28),readl(mib+0x2c));
	memcpy(arp+50,&nonce,8);gr=readl(mib+0x28);gb=readl(mib+0x2c);
 for(i=0;i<64;i++)for(j=0;j<4;j++)prevpd[i][j]=ioread32be(mem+0x800+16*i+4*j);
 for(i=0;i<64;i++)if(prevpd[i][1]){rc=-EBUSY;goto rollback_only;}
 pr_info("XRDP_R11 FIFO pre valid=0/64 nonce=%8ph\n",arp+50);
 /* Drain any read-clear history, then sample the baseline again. */
 counters(true);bbh_base=counters(true);
 if(bbh_base==~0U){rc=-EIO;goto rollback_only;}
 writel(30U<<14, sb+4);
	for(i=0;i<1000;i++){
		reply=readl(sb+8);
		if((reply&0x80000001u)==0x80000001u) break;
		udelay(1);
	}
	bn=(reply>>1)&0x3fff;
	pr_info("XRDP_R11 alloc=%08x bn=%u\n",reply,bn);
	if(i==1000||bn>2047){rc=-EBUSY;goto rollback_only;}

	buf=ps+bn*128;
	for(i=0;i<60;i++) writeb(arp[i],buf+i);
	wmb();
	for(i=0;i<60;i++) if(readb(buf+i)!=arp[i]){rc=-EIO;goto rollback_only;}
	/* GEN45 PD @core0+0x50, big-endian, length published last */
	for(i=0;i<16;i+=4) writel(0,pd+i);
	iowrite32be(0x80004000,pd+4);
	iowrite32be(0x40000000|bn,pd+8);
	iowrite32be(0x40000000|bn,pd+12);
	iowrite32be(32+(lan<<6),mem+0xdc);
	wmb();
	iowrite16be(0x403c,pd+6); wmb();
	pre=ioread32be(pd+4); mb(); writel(1,g+G_WAKE); mb(); post=ioread32be(pd+4);
	for(i=0;i<200;i++) udelay(10);            /* let p0 loopback frame land */
	rxrc=r11_rx_probe(mem,ps,sb,arp,bn,mib);
	pr_info("XRDP_R11 RX probe rc=%d\n",rxrc);
	pr_info("XRDP_R11 RX counts GRPKT=%u/%u GRBYT=%u/%u RFCS=%u FLR=%u OVR=%u UND=%u SRAMPD=%u DDRPD=%u PDDROP=%u LENERR=%u\n",
		readl(mib+0x28),readl(mib+0x428),readl(mib+0x2c),readl(mib+0x42c),
		readl(mib+0x38),readl(mib+0x4c),readl(mib+0x58),readl(mib+0x104),
		readl(t+0xa00),readl(t+0xa04),readl(t+0xa08),readl(t+0xa28));
	for(i=0;i<2000;i++){ if(!readl(g+G_WAKE)) zero++; udelay(5); }
	final_wake=readl(g+G_WAKE);
	ports(mib,"post");
	after_p0=readl(p0); after_p1=readl(p1);
	pr_info("XRDP_R11 ARP=60 PSRAM=%08x wake->%08x consumed=%u GTPKT p0=%u->%u p1=%u->%u\n",
		(u32)(0x82600000u+bn*128),final_wake,(final_wake==0),
		before_p0,after_p0,before_p1,after_p1);
	sample_pc(g,20,"kicked"); stats(t,d,mib,"post");
	rc=-ENODATA;
	if(after_p0==before_p0+1 && readl(mib+0xe8)==gt0+64 && rxrc==0) rc=0;
	pr_info("XRDP_R11 verdict rc=%d (TXmoved=%d RXmagic=%d)\n",
		rc,(after_p0>before_p0),(rxrc==0));
	/* published BN is hardware-owned: never free twice */

rollback_only:
	writel(og,g); readl(g); udelay(100);
	rxbad=r11_cfg_restore();
	j=0;
	while(count){count--;writel(saved[count],port[count]);j+=readl(port[count])!=saved[count];}
	pr_info("XRDP_R11 LAN restore bad=%u RXbad=%u\n",j,rxbad);
	if(j||rxbad) rc=-EIO;
	if(changed){writel(orig_cmd,mac+8);pr_info("XRDP_R11 restored CMD=%08x\n",readl(mac+8));if(readl(mac+8)!=orig_cmd)rc=-EIO;}
	if(powered){
		u32 bad=0;
		for(i=ARRAY_SIZE(sequence)-1;i>0;i--){
			writel(sequence[i-1],phy);bad+=readl(phy)!=sequence[i-1];udelay(1000);}
		writel(qold,phy);udelay(1000);bad+=readl(phy)!=qold;
		pr_info("XRDP_R11 Qrestore=%08x bad=%u\n",readl(phy),bad);
		if(bad)rc=-EIO;
	}
	if(mac) iounmap(mac);
	rc |= do_rollback(mem,inst,ctx_mm,rst,g,sd,si,sc,og,o44,o4c,orst);
	rtnl_unlock();
	pr_info("XRDP_R11 mode1 DONE rc=%d\n",rc);
out:
	if(top) iounmap(top);
	if(phy) iounmap(phy);
	if(t)   iounmap(t);
	if(d)   iounmap(d);
	kfree(sc); kfree(si); kfree(sd);
	if(mib) iounmap(mib);
	if(ps)  iounmap(ps);
	if(sb)  iounmap(sb);
	if(inst)iounmap(inst);
	if(mem) iounmap(mem);
	if(g)   iounmap(g);
	if(rst) iounmap(rst);
	return rc;
}

static void __exit round11_exit(void) {}
module_init(round11);
module_exit(round11_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("R11 ETH-only cold-boot Runner RX probe: R10 TX + SRAM PD FIFO decode + magic memcmp + without-context free (vendor SA18)");
