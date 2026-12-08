/*
 * rnr-ringhdr.c - TEWA-1000G (BCM6856) Runner MMIO ring header probe.
 *
 * READ-ONLY.  This tool performs no writes of any kind -- every access is a
 * volatile load from /dev/mem.  It exists so that the M1 eth0 investigation
 * can stop guessing where the CPU-RX ring read index lives:
 *
 *   v1.0.11 wrote a read index to rx_ring+0x0C (DRAM 0x0127e4cc) and the
 *   read-back was 0x012f while rx_idx was 58.  That address is the middle
 *   of descriptor 0, so the write corrupted the descriptor table instead of
 *   publishing an index.  rx_ring is DRAM; rdpa's ring base is MMIO
 *   0x82c00000 + RDD_CPU_RING_DESCRIPTORS_TABLE_ADDR_ARR[core].
 *
 * The static .data table is all 0xffffff sentinels (objdump -s rdpa.ko), so
 * the real offsets only exist at runtime.  Rather than recompile the kernel
 * driver to print them, this userspace tool dumps the candidate headers and
 * the DRAM descriptor table side by side.  Real hardware then says which
 * window is the ring header.
 *
 * Build (on CT210 with the OpenWrt toolchain):
 *   aarch64-openwrt-linux-musl-gcc -O2 -static -o rnr-ringhdr rnr-ringhdr.c
 *
 * Run on the ONT:
 *   ./rnr-ringhdr            # default: scan the five candidate windows
 *   ./rnr-ringhdr --full     # also dump 0x82c00000..0x82c20000 in 0x40 steps
 *
 * Safe under the project rules: no COM3, no flash, no PON registers, no TX
 * path.  It only reads the RNR/XRDP MMIO windows the driver already maps.
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>

#define RNR_BASE        0x82c00000u
#define RNR_WIN_SZ      0x00200000u   /* 2 MiB covers ring + RNR globals */

/* DRAM side, for side-by-side comparison with what the driver maps. */
#define DRAM_RXRING     0x0127e4c0u
#define DRAM_ENTRIES    1024u
#define DRAM_ENTRY_SZ   16u
#define DRAM_SZ         (DRAM_ENTRIES * DRAM_ENTRY_SZ)

static const uint32_t cand[] = { 0x000, 0x800, 0x900, 0xC00, 0x1000 };

static void *map_phys(int fd, uint32_t phys, size_t len)
{
    off_t off = (off_t)(phys & ~0xFFFu);
    size_t span = len + (phys & 0xFFFu);
    void *p = mmap(NULL, span, PROT_READ, MAP_SHARED, fd, off);
    if (p == MAP_FAILED)
        return NULL;
    return (void *)((char *)p + (phys & 0xFFFu));
}

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)((p[0] << 8) | p[1]);
}

static void dump_hdr(const char *tag, uint32_t phys, const uint8_t *h)
{
    int i;
    printf("%-10s %08x:", tag, phys);
    for (i = 0; i < 8; i++)
        printf(" %04x", be16(h + i * 2));
    printf("   | as32:");
    for (i = 0; i < 4; i++) {
        uint32_t v = ((uint32_t)h[i * 4] << 24) | ((uint32_t)h[i * 4 + 1] << 16) |
                     ((uint32_t)h[i * 4 + 2] << 8) | (uint32_t)h[i * 4 + 3];
        printf(" %08x", v);
    }
    printf("\n");
}

int main(int argc, char **argv)
{
    int full = (argc > 1 && strcmp(argv[1], "--full") == 0);
    int fd;
    uint8_t *mmio, *dram;
    unsigned i;

    fd = open("/dev/mem", O_RDONLY | O_SYNC);
    if (fd < 0) {
        perror("open /dev/mem");
        return 1;
    }

    printf("=== RNR ring header probe (READ-ONLY, %s) ===\n",
           full ? "full scan" : "candidates");
    printf("layout assumed by rdpa: +0x00 num_entries, +0x06 write_idx, "
           "+0x0C read_idx (16-bit big-endian)\n\n");

    mmio = map_phys(fd, RNR_BASE, RNR_WIN_SZ);
    if (!mmio) {
        perror("mmap RNR window");
        close(fd);
        return 1;
    }

    if (full) {
        uint32_t off;
        for (off = 0; off < RNR_WIN_SZ; off += 0x40)
            dump_hdr("RNRHDR", RNR_BASE + off, mmio + off);
    } else {
        for (i = 0; i < sizeof(cand) / sizeof(cand[0]); i++)
            dump_hdr("RNRHDR", RNR_BASE + cand[i], mmio + cand[i]);
    }

    printf("\n=== DRAM CPU-RX descriptor table (what the driver actually maps) ===\n");
    dram = map_phys(fd, DRAM_RXRING, DRAM_SZ);
    if (!dram) {
        perror("mmap DRAM rx ring");
    } else {
        dump_hdr("DRAMHDR", DRAM_RXRING, dram);
        for (i = 0; i < 4; i++) {
            const uint8_t *e = dram + i * DRAM_ENTRY_SZ;
            printf("  desc[%u] @%08x:", i, DRAM_RXRING + i * DRAM_ENTRY_SZ);
            printf(" w0=%08x w1=%08x w2=%08x w3=%08x\n",
                   be16(e) << 16 | be16(e + 2),
                   be16(e + 4) << 16 | be16(e + 6),
                   be16(e + 8) << 16 | be16(e + 10),
                   be16(e + 12) << 16 | be16(e + 14));
        }
    }

    printf("\nDone.  No write was performed.\n");
    close(fd);
    return 0;
}
