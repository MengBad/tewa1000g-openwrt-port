/*
 * nettest.c - tiny static ICMP ping for the TEWA-1000G initramfs
 *
 * The initramfs busybox is dynamically linked against musl and was built
 * without the ping applet (bin/busybox --list has no "ping"), so there was
 * no way to originate traffic from the shell -- which is exactly why
 * ndo_start_xmit() had never been called on the XRDP driver.  This tool is
 * the smallest thing that sends a real ICMP echo request and waits for the
 * reply, so one command exercises ARP + TX + RX at once.
 *
 * Build: aarch64-linux-gnu-gcc -O2 -static -o ping nettest.c
 * Usage: ping [-c COUNT] [-i SEC] [-s SIZE] [-w SEC] <ipv4>
 *
 * No DNS, no IPv6, no fragments: only what is needed on the serial console.
 */
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define DEF_COUNT	4
#define DEF_INTERVAL	1
#define DEF_SIZE	56		/* 64 bytes of ICMP in total */
#define MAX_SIZE	1400

struct icmphdr_ {
	unsigned char	type;
	unsigned char	code;
	unsigned short	checksum;
	unsigned short	id;
	unsigned short	seq;
};

static volatile sig_atomic_t stop_now;

static void on_signal(int sig)
{
	(void)sig;
	stop_now = 1;
}

static unsigned short csum(const void *data, int len)
{
	const unsigned short *p = data;
	unsigned int sum = 0;

	while (len > 1) {
		sum += *p++;
		len -= 2;
	}
	if (len == 1)
		sum += *(const unsigned char *)p;

	while (sum >> 16)
		sum = (sum & 0xffff) + (sum >> 16);

	return (unsigned short)~sum;
}

static double now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000.0 + ts.tv_nsec / 1000000.0;
}

static void usage(const char *p)
{
	fprintf(stderr,
		"usage: %s [-c count] [-i interval] [-s size] [-w timeout] <ipv4>\n",
		p);
}

int main(int argc, char **argv)
{
	struct sockaddr_in dst;
	struct timeval tv;
	unsigned char *pkt;
	const char *target = NULL;
	int count = DEF_COUNT, interval = DEF_INTERVAL, size = DEF_SIZE;
	int timeout_s = 0, opt, i, sent = 0, recvd = 0, s;
	unsigned short ident;
	double t_start;

	while ((opt = getopt(argc, argv, "c:i:s:w:h")) != -1) {
		switch (opt) {
		case 'c':
			count = atoi(optarg);
			if (count <= 0)
				count = DEF_COUNT;
			break;
		case 'i':
			interval = atoi(optarg);
			if (interval <= 0)
				interval = DEF_INTERVAL;
			break;
		case 's':
			size = atoi(optarg);
			if (size < 8)
				size = 8;
			if (size > MAX_SIZE)
				size = MAX_SIZE;
			break;
		case 'w':
			timeout_s = atoi(optarg);
			break;
		case 'h':
		default:
			usage(argv[0]);
			return opt == 'h' ? 0 : 2;
		}
	}

	if (optind < argc)
		target = argv[optind];
	if (!target) {
		usage(argv[0]);
		return 2;
	}

	memset(&dst, 0, sizeof(dst));
	dst.sin_family = AF_INET;
	if (inet_pton(AF_INET, target, &dst.sin_addr) != 1) {
		fprintf(stderr, "%s: not an IPv4 address\n", target);
		return 2;
	}

	s = socket(AF_INET, SOCK_DGRAM, IPPROTO_ICMP);
	if (s < 0) {
		/* No ping_group_range entry: fall back to a raw socket. */
		s = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
		if (s < 0) {
			fprintf(stderr, "socket: %s\n", strerror(errno));
			return 1;
		}
	}

	signal(SIGINT, on_signal);
	signal(SIGTERM, on_signal);

	pkt = calloc(1, (size_t)size);
	if (!pkt) {
		fprintf(stderr, "out of memory\n");
		close(s);
		return 1;
	}
	memset(pkt + sizeof(struct icmphdr_), 0xa5, (size_t)size - sizeof(struct icmphdr_));

	ident = (unsigned short)(getpid() & 0xffff);

	printf("PING %s (%s): %d data bytes\n", target, target, size);

	t_start = now_ms();
	for (i = 0; i < count && !stop_now; i++) {
		struct icmphdr_ *icmp = (struct icmphdr_ *)pkt;
		struct sockaddr_in from;
		socklen_t fromlen = sizeof(from);
		unsigned char rbuf[MAX_SIZE + 64];
		double t0, rtt;
		int n;

		icmp->type = 8;			/* echo request */
		icmp->code = 0;
		icmp->checksum = 0;
		icmp->id = htons(ident);
		icmp->seq = htons((unsigned short)(i + 1));
		icmp->checksum = csum(pkt, size);

		t0 = now_ms();
		n = sendto(s, pkt, (size_t)size, 0, (struct sockaddr *)&dst,
			   sizeof(dst));
		if (n < 0) {
			printf("sendto: %s\n", strerror(errno));
			break;
		}
		sent++;

		tv.tv_sec = (timeout_s > 0 && timeout_s < interval) ? timeout_s : interval;
		tv.tv_usec = 0;
		setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

		for (;;) {
			struct icmphdr_ *r;
			int off = 0;

			n = recvfrom(s, rbuf, sizeof(rbuf), 0,
				     (struct sockaddr *)&from, &fromlen);
			if (n < 0) {
				printf("Request timeout for icmp_seq %d\n", i + 1);
				break;
			}

			/*
			 * SOCK_RAW includes the IPv4 header; SOCK_DGRAM does
			 * not.  Locate the ICMP header either way instead of
			 * assuming, so both socket types work.
			 */
			if ((rbuf[0] >> 4) == 4)
				off = (rbuf[0] & 0x0f) * 4;
			if (n < off + (int)sizeof(struct icmphdr_))
				continue;
			r = (struct icmphdr_ *)(rbuf + off);
			if (r->type != 0 || r->code != 0)
				continue;	/* not an echo reply */
			if (ntohs(r->id) != ident)
				continue;
			if (ntohs(r->seq) != (unsigned short)(i + 1))
				continue;

			rtt = now_ms() - t0;
			printf("%d bytes from %s: icmp_seq=%d ttl=? time=%.1f ms\n",
			       n - off, inet_ntoa(from.sin_addr),
			       ntohs(r->seq), rtt);
			recvd++;
			break;
		}

		if (i + 1 < count && !stop_now)
			sleep((unsigned int)interval);
	}

	{
		double total = now_ms() - t_start;

		printf("\n--- %s ping statistics ---\n", target);
		printf("%d packets transmitted, %d received, %d%% packet loss, time %.0f ms\n",
		       sent, recvd,
		       sent ? (sent - recvd) * 100 / sent : 0, total);
	}

	free(pkt);
	close(s);
	return recvd ? 0 : 1;
}
