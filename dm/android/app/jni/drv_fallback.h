// Driver packages kept off after they failed (android_main.c host_start; tests: dm/android/app/jni/tests/t_drv_fallback.c). The phone's own driver is the default and
// a package is the player's option, so a package that fails is dropped by the app itself: this start and the next ones run on the phone's own driver until the player
// chooses a driver again (DriverPackages.java: choosing deletes driver_failed and driver_crashes in every game's folder; finding driver_failed, it switches every game
// to the phone's own driver and says why in the menu). Two ways a package fails:
//   · it did not load, or the phone's own driver answered in its place (vk_driver_open.h vkdrv_not_loaded → android_main.c dm_driver_note writes driver_failed: the
//     package's path, then why)
//   · two starts in a row closed in the graphics driver before 30 s of play on it (boot_state "start driver custom": "crashed" outside the game's own code, no
//     "playing", no mods on), counted here in driver_crashes (the package's path, then the count). The first crash leaves it on: safe_start.h makes that start a level
//     safer first, as it does on the phone's own driver; the second drops it, and the safe-start ladder starts over for the phone's own driver
// Called after env.txt is read and before safe_start / nr_fallback (they key on DM_VK_DRIVER). Returns 0: the driver as chosen; 1: the package kept off (it failed
// at an earlier start); 2: kept off from this start (its second crash: the caller tells the player). why: what failed, for the player's notice
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define DRV_CRASHES_MAX 2
static int drv_fallback(const char *files, char *why, size_t n) {
    char bp[1200], fp[1200], cp[1200], prev[512] = "", line[1100] = "", note[600] = "";
    snprintf(bp, sizeof bp, "%s/boot_state", files); snprintf(fp, sizeof fp, "%s/driver_failed", files); snprintf(cp, sizeof cp, "%s/driver_crashes", files);
    if (why && n) why[0] = 0;
    const char *drv = getenv("DM_VK_DRIVER");
    if (!drv || !*drv) { unlink(cp); return 0; }   // (the phone's own driver: nothing to count)
    FILE *f = fopen(fp, "r");
    if (f) { if (fgets(line, sizeof line, f)) line[strcspn(line, "\r\n")] = 0; if (fgets(note, sizeof note, f)) note[strcspn(note, "\r\n")] = 0; fclose(f);
        if (!strcmp(line, drv)) {
            fprintf(stderr, "boot: the driver package %s failed at an earlier start (%s): the phone's own driver is used until a driver is chosen again in the settings\n", drv, *note ? note : "?");
            if (why && n) snprintf(why, n, "%s", note);
            setenv("DM_VK_DRIVER_NOT_LOADED", drv, 1); unsetenv("DM_VK_DRIVER"); return 1; }
        unlink(fp); }   // (another package's: the player chose again since)
    f = fopen(bp, "r"); if (f) { size_t k = fread(prev, 1, sizeof prev - 1, f); prev[k] = 0; fclose(f); }
    int had_mods = strstr(prev, "mods 0") == NULL && strstr(prev, "mods ") != NULL;
    int crash = strstr(prev, "start driver custom") && strstr(prev, "crashed") && !strstr(prev, "in the game's code") && !strstr(prev, "playing") && !had_mods;
    if (!crash) { unlink(cp); return 0; }   // (counted in a row: a start that played, or ended otherwise, starts the count over)
    int count = 0; line[0] = 0; f = fopen(cp, "r");
    if (f) { if (fgets(line, sizeof line, f)) line[strcspn(line, "\r\n")] = 0; char c[16] = ""; if (fgets(c, sizeof c, f)) count = atoi(c); fclose(f); }
    if (strcmp(line, drv)) count = 0;
    count++;
    if (count < DRV_CRASHES_MAX) {
        f = fopen(cp, "w"); if (f) { fprintf(f, "%s\n%d\n", drv, count); fclose(f); }
        fprintf(stderr, "boot: the last start closed in the graphics driver on the driver package %s (%d of %d): kept for now; at %d the phone's own driver is used\n", drv, count, DRV_CRASHES_MAX, DRV_CRASHES_MAX);
        return 0; }
    unlink(cp);
    snprintf(note, sizeof note, "it closed the game %d times in a row while starting its graphics", count);
    f = fopen(fp, "w"); if (f) { fprintf(f, "%s\n%s\n", drv, note); fclose(f); }
    fprintf(stderr, "boot: [RED] the driver package %s: %s: the phone's own driver is used from this start (choose the package again in the settings to retry it)\n", drv, note);
    if (why && n) snprintf(why, n, "%s", note);
    setenv("DM_VK_DRIVER_NOT_LOADED", drv, 1); unsetenv("DM_VK_DRIVER"); return 2;
}
