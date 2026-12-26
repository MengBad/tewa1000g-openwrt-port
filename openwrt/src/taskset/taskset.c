#define _GNU_SOURCE
#include <sched.h>
/*
 * 极简静态 taskset (内核 call_usermodehelper 调用)
 * 用法:
 *   taskset -p <hex_mask> <pid>   -> sched_setaffinity(pid), 返回 0
 *   taskset <hex_mask> <cmd...>   -> 设当前进程 affinity 后 execvp
 *   taskset -p <pid>              -> 打印当前 affinity mask
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sched.h>
#include <unistd.h>
#include <errno.h>
#include <sys/wait.h>

int main(int argc, char **argv)
{
    cpu_set_t mask;
    char *end;
    unsigned long long hex;
    int idx = 1;

    if (argc < 2) {
        fprintf(stderr, "usage: taskset [-p] <mask> [pid|cmd...]\n");
        return 1;
    }

    if (strcmp(argv[1], "-p") == 0) {
        int show = (argc == 3);       /* taskset -p <pid> -> 查询 */
        int is_set = (argc >= 4);     /* taskset -p <mask> <pid> -> 设置 */
        if (show) {
            pid_t pid = (pid_t)strtol(argv[2], &end, 10);
            if (sched_getaffinity(pid, sizeof(mask), &mask) == 0) {
                unsigned long long m = 0;
                int i;
                for (i = 0; i < CPU_SETSIZE && i < 64; i++)
                    if (CPU_ISSET(i, &mask)) m |= (1ULL << i);
                printf("pid %d's current affinity mask: %llx\n", pid, m);
                return 0;
            }
            return 1;
        }
        if (is_set) {
            hex = strtoull(argv[2], &end, 16);
            pid_t pid = (pid_t)strtol(argv[3], &end, 10);
            CPU_ZERO(&mask);
            int i;
            for (i = 0; i < 64; i++)
                if (hex & (1ULL << i)) CPU_SET(i, &mask);
            if (sched_setaffinity(pid, sizeof(mask), &mask) == 0)
                return 0;
            return 1;
        }
        return 1;
    }

    /* taskset <mask> <cmd...> */
    hex = strtoull(argv[1], &end, 16);
    CPU_ZERO(&mask);
    int i;
    for (i = 0; i < 64; i++)
        if (hex & (1ULL << i)) CPU_SET(i, &mask);
    if (sched_setaffinity(0, sizeof(mask), &mask) != 0)
        return 1;
    if (argc > 2) {
        execvp(argv[2], &argv[2]);
        return 127;
    }
    return 0;
}
