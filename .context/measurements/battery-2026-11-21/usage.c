#include <libproc.h>
#include <sys/resource.h>
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char **argv) {
 struct rusage_info_v6 r = {0};
 if (argc != 2 || proc_pid_rusage(atoi(argv[1]), RUSAGE_INFO_V6, (rusage_info_t *)&r)) { perror("proc_pid_rusage"); return 1; }
 printf("{\"cpu_mach_ticks\":%llu,\"idle_wakeups\":%llu,\"interrupt_wakeups\":%llu,\"energy_nj\":%llu,\"instructions\":%llu}\n", r.ri_user_time+r.ri_system_time,r.ri_pkg_idle_wkups,r.ri_interrupt_wkups,r.ri_energy_nj,r.ri_instructions);
}
