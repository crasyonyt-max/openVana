/* openVana 27 — vana-notify: show a desktop notification.
 *   vana-notify [-a app] [-i icon] [-t milliseconds] "Summary" ["Body"] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <systemd/sd-bus.h>

int main(int argc, char **argv) {
    const char *app = "vana-notify", *icon = "", *summary, *body = "";
    int timeout = -1, o;
    while ((o = getopt(argc, argv, "a:i:t:h")) != -1) {
        switch (o) {
        case 'a': app = optarg; break;
        case 'i': icon = optarg; break;
        case 't': timeout = atoi(optarg); break;
        default:
            fprintf(stderr, "usage: vana-notify [-a app] [-i icon] [-t ms] SUMMARY [BODY]\n");
            return 2;
        }
    }
    if (optind >= argc) { fprintf(stderr, "usage: vana-notify [-a app] [-i icon] [-t ms] SUMMARY [BODY]\n"); return 2; }
    summary = argv[optind];
    if (optind + 1 < argc) body = argv[optind + 1];

    sd_bus *bus = NULL;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message *reply = NULL;
    int r = sd_bus_open_user(&bus);
    if (r < 0) { fprintf(stderr, "vana-notify: no session bus (%s)\n", strerror(-r)); return 1; }
    r = sd_bus_call_method(bus, "org.freedesktop.Notifications", "/org/freedesktop/Notifications",
                           "org.freedesktop.Notifications", "Notify", &err, &reply, "susssasa{sv}i",
                           app, 0, icon, summary, body, 0, 0, timeout);
    if (r < 0) { fprintf(stderr, "vana-notify: %s\n", err.message ? err.message : strerror(-r)); return 1; }
    uint32_t id = 0;
    sd_bus_message_read(reply, "u", &id);
    printf("%u\n", id);
    sd_bus_message_unref(reply);
    sd_bus_unref(bus);
    return 0;
}
