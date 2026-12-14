/* openVana 27 — vana-checkpass: checks the password of the user who runs it (for the lock screen).
 * Installed setuid root so it can read /etc/shadow; it only ever checks the caller's own account.
 *   vana-checkpass        password on stdin, exit 0 if it is right (waits 2 s when it is wrong)
 *   vana-checkpass -e     exit 0 if the account has no password at all
 *   vana-checkpass -u USER [-e]   (root only, for the login screen) the same for USER */
#define _GNU_SOURCE
#include <crypt.h>
#include <pwd.h>
#include <shadow.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv) {
    struct passwd *pw = getpwuid(getuid());
    if (argc > 2 && !strcmp(argv[1], "-u")) {
        if (getuid() != 0) return 2;               /* only the login screen (root) may check others */
        pw = getpwnam(argv[2]);
        argc -= 2;
        argv += 2;
    }
    if (!pw) { sleep(2); return 2; }
    const char *hash = pw->pw_passwd;
    struct spwd *sp = getspnam(pw->pw_name);
    if (sp) hash = sp->sp_pwdp;
    if (!hash) hash = "!";
    if (argc > 1 && !strcmp(argv[1], "-e")) return *hash ? 1 : 0;

    char buf[512];
    size_t n = fread(buf, 1, sizeof buf - 1, stdin);
    buf[n] = 0;
    int ok;
    if (!*hash) ok = 1;                                   /* account without password */
    else if (hash[0] == '!' || hash[0] == '*') ok = 0;    /* locked account */
    else {
        const char *c = crypt(buf, hash);
        ok = c && !strcmp(c, hash);
    }
    explicit_bzero(buf, sizeof buf);
    if (!ok) { sleep(2); return 1; }
    return 0;
}
