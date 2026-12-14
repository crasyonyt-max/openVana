/* openVana 27 — vana-login: the login manager on the first console (run by vana-login.service as root).
 *
 * Loop:  show the login screen ("vanawm --greeter", prints the user name that logged in)
 *        → start that person's desktop session (openvana27-session) as them
 *        → when they log out, show the login screen again.
 * Automatic login: /etc/openvana/autologin holds a user name; that user skips the login
 * screen once after boot (Settings → Users → "Log in automatically"). */
#define _GNU_SOURCE
#include <errno.h>
#include <grp.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static void trim(char *s) {
    s[strcspn(s, "\r\n \t")] = 0;
}

/* run the login screen and return the user who logged in ("" on failure) */
static void greeter(char *user, size_t n) {
    user[0] = 0;
    int p[2];
    if (pipe(p)) return;
    pid_t pid = fork();
    if (pid == 0) {
        dup2(p[1], 1);
        close(p[0]);
        close(p[1]);
        mkdir("/run/vana-greeter", 0700);
        setenv("XDG_RUNTIME_DIR", "/run/vana-greeter", 1);
        setenv("HOME", "/root", 1);
        setenv("USER", "root", 1);
        setenv("WLR_NO_HARDWARE_CURSORS", "1", 1);   /* the login screen has no clients: draw the cursor itself */
        /* same renderer choice as a desktop session (CPU renderer on virtual graphics) */
        if (system("for d in /sys/class/drm/card[0-9]*/device/driver; do case $(basename $(readlink -f $d)) in "
                   "virtio_gpu|virtio-pci|bochs-drm|bochs|cirrus|cirrus-qemu|qxl|vmwgfx|simple-framebuffer|simpledrm|efi-framebuffer) ;; "
                   "*) exit 1;; esac; done; exit 0") == 0)
            setenv("WLR_RENDERER", "pixman", 1);
        FILE *log = fopen("/var/log/vana-greeter.log", "w");
        if (log) dup2(fileno(log), 2);
        execl("/usr/bin/vanawm", "vanawm", "--greeter", (char *)NULL);
        _exit(127);
    }
    close(p[1]);
    FILE *f = fdopen(p[0], "r");
    if (f && fgets(user, n, f)) trim(user);
    if (f) fclose(f);
    waitpid(pid, NULL, 0);
}

static void session(struct passwd *pw) {
    pid_t pid = fork();
    if (pid == 0) {
        char rt[64];
        snprintf(rt, sizeof rt, "/run/user/%u", (unsigned)pw->pw_uid);
        mkdir("/run/user", 0755);
        mkdir(rt, 0700);
        if (chown(rt, pw->pw_uid, pw->pw_gid)) { /* the session falls back to /tmp */ }
        if (initgroups(pw->pw_name, pw->pw_gid) || setgid(pw->pw_gid) || setuid(pw->pw_uid)) _exit(1);
        if (chdir(pw->pw_dir)) { if (chdir("/")) {} }
        const char *term = getenv("TERM");
        char *t = strdup(term ? term : "linux");
        clearenv();
        setenv("HOME", pw->pw_dir, 1);
        setenv("USER", pw->pw_name, 1);
        setenv("LOGNAME", pw->pw_name, 1);
        setenv("SHELL", pw->pw_shell && *pw->pw_shell ? pw->pw_shell : "/bin/bash", 1);
        setenv("PATH", "/usr/local/bin:/usr/bin:/usr/sbin", 1);
        setenv("TERM", t, 1);
        setenv("XDG_RUNTIME_DIR", rt, 1);
        setenv("VANA_LOGIN", "1", 1);          /* /etc/profile.d must not start a second desktop */
        /* a login shell reads /etc/profile and ~/.bash_profile (PATH, language, ...) */
        execl("/bin/bash", "-bash", "-l", "-c", "exec openvana27-session", (char *)NULL);
        _exit(127);
    }
    if (pid > 0) waitpid(pid, NULL, 0);
}

int main(void) {
    signal(SIGINT, SIG_IGN);
    signal(SIGQUIT, SIG_IGN);
    int first = 1;
    for (;;) {
        char user[256] = "";
        if (first) {
            FILE *f = fopen("/etc/openvana/autologin", "r");
            if (f) {
                if (fgets(user, sizeof user, f)) trim(user);
                fclose(f);
            }
            first = 0;
        }
        if (!*user) greeter(user, sizeof user);
        struct passwd *pw = *user ? getpwnam(user) : NULL;
        if (!pw) { sleep(1); continue; }
        session(pw);
    }
}
