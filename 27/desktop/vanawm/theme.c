/* openVana 27 — colour themes shared by the desktop and the apps.
 * The setting is one word in ~/.config/openvana/theme (Settings → Appearance). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "gfx.h"

const char *const vana_theme_names[VANA_THEMES] = { "Synthwave", "Sunset", "Ocean", "Vaporwave" };
static const double themes[VANA_THEMES][5][3] = {
    /*   pink                      cyan                      violet                    night                     sun */
    { { 1.000, 0.169, 0.839 }, { 0.247, 0.843, 1.000 }, { 0.541, 0.231, 1.000 }, { 0.043, 0.016, 0.125 }, { 1.000, 0.824, 0.247 } },
    { { 1.000, 0.333, 0.200 }, { 1.000, 0.741, 0.200 }, { 0.800, 0.160, 0.420 }, { 0.090, 0.020, 0.060 }, { 1.000, 0.900, 0.500 } },
    { { 0.169, 0.980, 0.780 }, { 0.247, 0.600, 1.000 }, { 0.160, 0.360, 0.900 }, { 0.010, 0.040, 0.110 }, { 0.700, 1.000, 0.950 } },
    { { 1.000, 0.443, 0.808 }, { 0.004, 0.804, 0.996 }, { 0.725, 0.404, 1.000 }, { 0.100, 0.050, 0.190 }, { 1.000, 0.984, 0.588 } },
};
double vana_theme[5][3] = {
    { 1.000, 0.169, 0.839 }, { 0.247, 0.843, 1.000 }, { 0.541, 0.231, 1.000 }, { 0.043, 0.016, 0.125 }, { 1.000, 0.824, 0.247 },
};

void vana_theme_set(int n) {
    if (n < 0 || n >= VANA_THEMES) n = 0;
    memcpy(vana_theme, themes[n], sizeof vana_theme);
}
int vana_theme_load(void) {
    char path[512], name[64] = "";
    const char *home = getenv("HOME");
    snprintf(path, sizeof path, "%s/.config/openvana/theme", home ? home : "/root");
    FILE *f = fopen(path, "r");
    if (f) {
        if (fgets(name, sizeof name, f)) name[strcspn(name, "\r\n ")] = 0;
        fclose(f);
    }
    int n = 0;
    for (int i = 0; i < VANA_THEMES; i++) if (!strcasecmp(name, vana_theme_names[i])) n = i;
    vana_theme_set(n);
    return n;
}
