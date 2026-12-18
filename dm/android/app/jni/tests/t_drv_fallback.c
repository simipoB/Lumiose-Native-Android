// Driver package fallback unit test (drv_fallback.h): a package that failed before stays off (driver_failed for its path; another package's file is dropped), two
// starts in a row that closed in the graphics driver on a package drop it (the first only counts), and what does not count: the phone's own driver, a crash in the
// game's own code, after play, with mods on, a start that ended well in between, another package's count. A scratch folder stands in for the app's files.
// Linux / WSL / macOS: cc -o /tmp/t_drv_fallback t_drv_fallback.c && /tmp/t_drv_fallback
#include "../drv_fallback.h"
#include <sys/stat.h>

static int checks, fails;
#define CHECK(c, s) do { checks++; int ok_ = !!(c); fails += !ok_; printf("%s %s\n", ok_ ? "✓" : "✗", s); } while (0)
static char D[256];
static void put(const char *name, const char *text) {
    char p[400]; snprintf(p, sizeof p, "%s/%s", D, name);
    if (!text) { unlink(p); return; }
    FILE *f = fopen(p, "w"); fputs(text, f); fclose(f);
}
static const char *get(const char *name) {
    static char b[512]; char p[400]; snprintf(p, sizeof p, "%s/%s", D, name); b[0] = 0;
    FILE *f = fopen(p, "r"); if (!f) return NULL; size_t k = fread(b, 1, sizeof b - 1, f); b[k] = 0; fclose(f); return b;
}
static int is(const char *k, const char *v) { const char *e = getenv(k); return v ? e && !strcmp(e, v) : !e; }
static void drv(const char *d) { unsetenv("DM_VK_DRIVER_NOT_LOADED"); if (d) setenv("DM_VK_DRIVER", d, 1); else unsetenv("DM_VK_DRIVER"); }
static const char *P = "/data/user/0/x/files/drivers/Turnip/vulkan.ad07xx.so", *Q = "/data/user/0/x/files/drivers/PanVK/libvulkan_panfrost.so";
static const char *CRASH = "start driver custom mods 0\ncrashed\n", *CRASH_DEV = "start driver custom mods 0\ndevice\ncrashed\n";

int main(void) {
    snprintf(D, sizeof D, "/tmp/t_drv_fallback.%d", (int)getpid()); mkdir(D, 0700);
    char why[600];

    drv(NULL); put("boot_state", "start driver stock mods 0\ncrashed\n"); put("driver_crashes", "x\n1\n");
    CHECK(drv_fallback(D, why, sizeof why) == 0 && !get("driver_crashes") && !get("driver_failed"), "the phone's own driver: nothing counted, an old count dropped");

    drv(P); put("boot_state", NULL);
    CHECK(drv_fallback(D, why, sizeof why) == 0 && is("DM_VK_DRIVER", P) && !get("driver_crashes"), "a package, no crash before: used");

    drv(P); put("boot_state", CRASH);
    CHECK(drv_fallback(D, why, sizeof why) == 0 && is("DM_VK_DRIVER", P), "the first crash before the device on the package: still used (safe_start goes a level up first)");
    CHECK(get("driver_crashes") && !strcmp(get("driver_crashes"), "/data/user/0/x/files/drivers/Turnip/vulkan.ad07xx.so\n1\n"), "the first crash counted for this package");

    drv(P); put("boot_state", CRASH_DEV);
    CHECK(drv_fallback(D, why, sizeof why) == 2, "the second crash in a row (after the device came up): dropped from this start");
    CHECK(is("DM_VK_DRIVER", NULL) && is("DM_VK_DRIVER_NOT_LOADED", P), "DM_VK_DRIVER unset, DM_VK_DRIVER_NOT_LOADED names the package");
    CHECK(get("driver_failed") && !strncmp(get("driver_failed"), "/data/user/0/x/files/drivers/Turnip/vulkan.ad07xx.so\nit closed the game 2 times", 70), "driver_failed: its path and why");
    CHECK(!get("driver_crashes") && strstr(why, "2 times in a row") != NULL, "the count gone, the reason for the player's notice");

    drv(P); put("boot_state", "start driver stock mods 0\ndevice\nplaying\n");
    CHECK(drv_fallback(D, why, sizeof why) == 1 && is("DM_VK_DRIVER", NULL) && is("DM_VK_DRIVER_NOT_LOADED", P), "the next start: still kept off (driver_failed is its path)");
    CHECK(strstr(why, "2 times") != NULL, "... with the earlier reason");

    put("driver_failed", "/data/user/0/x/files/drivers/Turnip/vulkan.ad07xx.so\nthe driver package did not load (x: the phone's own driver answered)\n");
    drv(P); put("boot_state", NULL);
    CHECK(drv_fallback(D, why, sizeof why) == 1 && is("DM_VK_DRIVER", NULL) && strstr(why, "did not load") != NULL, "a package dm_driver_note marked as not loaded: kept off");

    drv(Q); put("boot_state", NULL);
    CHECK(drv_fallback(D, why, sizeof why) == 0 && is("DM_VK_DRIVER", Q) && !get("driver_failed"), "another package chosen since: used, the old mark dropped");

    static const struct { const char *state, *what; } no[] = {
        { "start driver custom mods 0\ndevice\ncrashed in the game's code\n", "a crash in the game's own code: not counted" },
        { "start driver custom mods 0\ndevice\nplaying\ncrashed\n", "a crash after 30 s of play: not counted" },
        { "start driver custom mods 2\ndevice\ncrashed\n", "a crash with mods on (they are switched off instead): not counted" },
        { "start driver stock mods 0\ndevice\ncrashed\n", "a crash on the phone's own driver (the package dropped before): not counted" },
    };
    for (unsigned i = 0; i < sizeof no / sizeof *no; i++) {
        drv(Q); put("driver_crashes", "/data/user/0/x/files/drivers/PanVK/libvulkan_panfrost.so\n1\n"); put("boot_state", no[i].state);
        CHECK(drv_fallback(D, why, sizeof why) == 0 && is("DM_VK_DRIVER", Q) && !get("driver_crashes") && !get("driver_failed"), no[i].what);
    }

    drv(Q); put("driver_crashes", "/data/user/0/x/files/drivers/Turnip/vulkan.ad07xx.so\n1\n"); put("boot_state", CRASH);
    CHECK(drv_fallback(D, why, sizeof why) == 0 && is("DM_VK_DRIVER", Q) && !strcmp(get("driver_crashes"), "/data/user/0/x/files/drivers/PanVK/libvulkan_panfrost.so\n1\n"),
          "another package's count: this package's first crash counts from 1");

    drv(Q); put("boot_state", NULL);
    CHECK(drv_fallback(D, why, sizeof why) == 0 && !get("driver_crashes"), "a start that ended well in between: the count starts over");
    drv(Q); put("boot_state", CRASH);
    CHECK(drv_fallback(D, why, sizeof why) == 0 && is("DM_VK_DRIVER", Q), "... so the next crash is a first one again");

    put("boot_state", NULL); put("driver_crashes", NULL); put("driver_failed", NULL); rmdir(D);
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
