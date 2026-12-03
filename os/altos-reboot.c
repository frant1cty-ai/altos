/* altos-reboot [bootloader|recovery] : clean shutdown, then restart (into the named mode) */
#include <linux/reboot.h>
#include <signal.h>
#include <stdio.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
int main(int c, char **v) {
  sync(); signal(SIGHUP, SIG_IGN); signal(SIGPIPE, SIG_IGN);
  if (c < 2) { if (kill(1, SIGTERM)) { perror("init"); return 1; } return 0; } /* busybox init: reboot */
  kill(1, SIGTSTP); /* init stops respawning while we stop everything */
  pid_t p = fork(); if (!p) { execl("/usr/sbin/altos-down", "altos-down", (char *)0); _exit(127); }
  if (p > 0) { int s, i = 0; while (waitpid(p, &s, WNOHANG) == 0 && i++ < 150) usleep(100000); }
  sync(); syscall(SYS_reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2, LINUX_REBOOT_CMD_RESTART2, v[1]); perror("reboot"); return 1;
}
