/* altos-jail UID ROOT CMD... : chroot, drop to UID with only group 3003 (inet, required by this kernel for sockets),
   no new privileges, limits, a syscall deny-list, and no descriptors beyond 0-4. Refuses to continue if any step fails. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#ifndef JAIL_ARCH
#define JAIL_ARCH AUDIT_ARCH_AARCH64
#endif
#ifndef SKIP_SECCOMP
#define SKIP_SECCOMP 0 /* tests under emulation only */
#endif
#include <sys/ioctl.h>
#include <sound/asound.h>
#define D(n) BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, n, 0, 1), BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM)
static int die(const char *w) { fprintf(stderr, "altos-jail: %s: %s\n", w, strerror(errno)); return 126; }
int main(int c, char **v) {
  if (c < 4) return 2;
  uid_t u = atoi(v[1]); if (u < 5000 || u > 5999) return 2;
  for (int i = getenv("ALTOS_VIDEO_FDS") ? 5 : 3; i < 1024; i++) close(i);
  gid_t g = 3003; struct rlimit core = {0, 0}, mem = {3000l << 20, 3000l << 20}, files = {256, 256}, proc = {200, 200};
  if (chdir(v[2]) || chroot(".") || chdir("/")) return die("chroot");
  if (setgroups(1, &g)) return die("setgroups");
  if (setresgid(u, u, u)) return die("setresgid");
  if (setresuid(u, u, u)) return die("setresuid");
  if (!setuid(0) || !setgid(0) || getuid() != u || geteuid() != u) return die("privileges were not dropped");
  if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0)) return die("no_new_privs");
  if (setrlimit(RLIMIT_CORE, &core) || setrlimit(RLIMIT_NOFILE, &files) || setrlimit(RLIMIT_NPROC, &proc) || setrlimit(RLIMIT_DATA, &mem)) return die("rlimit");
  static struct sock_filter f[] = {
    BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, arch)), BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, JAIL_ARCH, 1, 0), BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL),
    BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
    D(SYS_ptrace), D(SYS_process_vm_readv), D(SYS_process_vm_writev), D(SYS_mount), D(SYS_umount2), D(SYS_pivot_root), D(SYS_chroot), D(SYS_reboot), D(SYS_kexec_load), D(SYS_init_module), D(SYS_finit_module), D(SYS_delete_module), D(SYS_bpf), D(SYS_perf_event_open), D(SYS_keyctl), D(SYS_add_key), D(SYS_request_key), D(SYS_swapon), D(SYS_swapoff), D(SYS_unshare), D(SYS_setns), D(SYS_syslog), D(SYS_userfaultfd), D(SYS_open_by_handle_at),
    /* sound: the player may play, but never change the mixer (speaker routing, volume) or add controls */
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_ioctl, 0, 19) /* skip the load and 9 two-step checks */, BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, args[1])),
    D(SNDRV_CTL_IOCTL_ELEM_WRITE), D(SNDRV_CTL_IOCTL_ELEM_ADD), D(SNDRV_CTL_IOCTL_ELEM_REPLACE), D(SNDRV_CTL_IOCTL_ELEM_REMOVE),
    D(SNDRV_CTL_IOCTL_TLV_WRITE), D(SNDRV_CTL_IOCTL_TLV_COMMAND), D(SNDRV_CTL_IOCTL_ELEM_LOCK), D(SNDRV_CTL_IOCTL_ELEM_UNLOCK), D(SNDRV_CTL_IOCTL_POWER),
    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)};
  struct sock_fprog p = {sizeof f / sizeof f[0], f};
  if (!SKIP_SECCOMP && prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &p)) return die("seccomp");
  char *term = getenv("TERM"), t[64]; snprintf(t, 64, "TERM=%s", term ? term : "xterm-256color");
  int music = u == 5002; /* 5001 YouTube (/opt/altos-video), 5002 Spotify (/opt/altos-spotify) */
  char *env[] = {"PATH=/usr/local/bin:/usr/bin:/bin", music ? "HOME=/home/music" : "HOME=/home/tube", "LANG=C.UTF-8", music ? "USER=music" : "USER=tube",
                 music ? "XDG_RUNTIME_DIR=/run/altos-music" : "XDG_RUNTIME_DIR=/run/altos-play", t, 0};
  execve(v[3], v + 3, env); return die(v[3]);
}
