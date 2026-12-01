#ifndef SYS_MONITOR_H
#define SYS_MONITOR_H

#include <sys/types.h>

void print_system_banner(void);
double get_system_load_1m(void);
long get_process_rss_kb(pid_t pid);

#endif
