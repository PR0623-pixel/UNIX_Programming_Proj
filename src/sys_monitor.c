#include "sys_monitor.h"
#include "common.h"
#include <sys/utsname.h>

#ifdef __APPLE__
#include <mach/mach.h>
#endif

void print_system_banner(void) {
    struct utsname uts;
    if (uname(&uts) == 0) {
        printf("[SYS] OS: %s | Host: %s | Release: %s | Arch: %s\n",
               uts.sysname, uts.nodename, uts.release, uts.machine);
    }
}

double get_system_load_1m(void) {
    double load[3];
    if (getloadavg(load, 3) != -1) {
        return load[0];
    }
    return 0.0;
}

long get_process_rss_kb(pid_t pid) {
#if defined(__linux__)
    char path[64], line[256];
    long rss_kb = 0;
    snprintf(path, sizeof(path), "/proc/%d/status", pid);
    FILE *fp = fopen(path, "r");
    if (!fp) return -1;

    while (fgets(line, sizeof(line), fp)) {
        if (strncmp(line, "VmRSS:", 6) == 0) {
            sscanf(line + 6, "%ld", &rss_kb);
            break;
        }
    }
    fclose(fp);
    return rss_kb;

#elif defined(__APPLE__)
    (void)pid;
    struct mach_task_basic_info info;
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO,
                  (task_info_t)&info, &count) == KERN_SUCCESS) {
        return (long)(info.resident_size / 1024);
    }
    return -1;
#else
    (void)pid;
    return -1;
#endif
}
