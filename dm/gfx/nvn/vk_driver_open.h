// The Vulkan driver package (DM_VK_DRIVER=<folder>/<library>, chosen on the setup screen: Mesa Turnip for Adreno, Mesa PanVK for Mali, RADV or Samsung's own for
//   Xclipse), opened the same way by every renderer and by the driver check: the NVN->Vulkan engine (nvn_vk.c vk_open), the native renderer (dm/gfx/native/nr_core.c
//   vk_load) and the probe library (probe/jni/probe_vk.c). Kept here, outside nvn_vk.c, so a build without the engine (Makefile.host NATIVE_ONLY=1) opens driver
//   packages as before.
//   Through libadrenotools (BSD-2-Clause, shipped in the app with its hook libraries) first. Despite its name it is not Adreno-only: it loads the system's libvulkan
//   in a namespace of its own and hands it the package in place of whatever "vulkan.*" HAL library the phone names (vulkan.adreno.so, vulkan.mali.so,
//   vulkan.samsung.so), with the package's folder as that library's search path, so a package's own extra libraries are found and Android's loader still makes the
//   window's swapchain. Every package checked on 12-17 (Turnip, Qualcomm's, PanVK, RADV, Samsung's Xclipse builds) is such a HAL library ("HMI"). When adrenotools is
//   missing or fails, the library itself, RTLD_GLOBAL (PanVK talks to the Mali kernel driver, kbase, on its own and needs none of the Adreno hooks; its own libraries
//   resolve against it): that works only for a library with a loader entry point (Mesa's vk_icdGetInstanceProcAddr: PanVK, RADV) whose dependencies an app may load.
//   When that fails too, NULL: the caller opens the system's libvulkan, and the package is noted as not loaded (vkdrv_not_loaded).
//   adrenotools itself falls back to the phone's own driver without saying so when the package does not load inside it, so after the device is made each renderer
//   asks vkdrv_pkg_wrong whether the package is really what answers. The package's sha256 and name (DM_VK_DRIVER_SHA256 / DM_VK_DRIVER_NAME, DriverPackages.java)
//   go into the log line. Header only (static): each user builds it into its own library. The caller includes the Vulkan headers first (PFN_vkGetInstanceProcAddr)
#pragma once
#include <dlfcn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

typedef void (*vkdrv_log_fn)(const char *fmt, ...);
static inline int vkdrv_custom(void) { const char *d = getenv("DM_VK_DRIVER"); return d && *d; }   // a driver package is chosen (this start may still fall back)
// The chosen package did not load, or is not what answers: this run goes on with the phone's own driver. DM_VK_DRIVER unset for the rest of the run (the quirk table,
//   the crash markers and the safe starts see the phone's own driver), DM_VK_DRIVER_NOT_LOADED names the package, and the app is told (android_main.c dm_driver_note:
//   the setup screen's notice, the debug report's gpu.txt, and driver_failed, which keeps the next starts on the phone's own driver until the player chooses again).
//   Not in the driver check's process (libdmprobe.so has no dm_driver_note): the app reads the check's own journal there
static inline void vkdrv_not_loaded(const char *why) {
    const char *drv = getenv("DM_VK_DRIVER"); if (!drv || !*drv) return;
    setenv("DM_VK_DRIVER_NOT_LOADED", drv, 1); unsetenv("DM_VK_DRIVER");
    extern void dm_driver_note(const char *text) __attribute__((weak)); if (dm_driver_note) dm_driver_note(why);
}
// the library's entry point: vkGetInstanceProcAddr, or a Mesa driver's loader entry point when it was opened directly (vk_icdGetInstanceProcAddr; then the loader's
//   handshake first, vk_icdNegotiateLoaderICDInterfaceVersion, as the Khronos loader makes it before any other call: version 5, the last one an ICD on Android uses)
static inline PFN_vkGetInstanceProcAddr vkdrv_gipa(void *lib) {
    if (!lib) return NULL;
    PFN_vkGetInstanceProcAddr g = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
    if (g) return g;
    g = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vk_icdGetInstanceProcAddr");
    typedef VkResult (*negotiate_fn)(uint32_t *);
    negotiate_fn ng = (negotiate_fn)dlsym(lib, "vk_icdNegotiateLoaderICDInterfaceVersion"); uint32_t v = 5;
    if (g && ng && ng(&v) != VK_SUCCESS) return NULL;   // (VK_ERROR_INCOMPATIBLE_DRIVER: the driver refuses a loader of this kind)
    return g;
}
// the package opened, or NULL (none chosen, not Android, or it could not be opened: then logged and noted, and the caller opens the system's driver); *how: what was done
static void *vkdrv_open_custom(vkdrv_log_fn log, const char **how) {
    static const char *dummy; if (!how) how = &dummy;
    *how = "the system driver";
#ifdef __ANDROID__
    const char *drv = getenv("DM_VK_DRIVER");
    if (!drv || !*drv) return NULL;
    const char *sha = getenv("DM_VK_DRIVER_SHA256"), *nm = getenv("DM_VK_DRIVER_NAME"); char sh[48] = "", nmb[200] = "";
    if (sha && *sha) snprintf(sh, sizeof sh, " (sha256 %.16s\xe2\x80\xa6)", sha);
    if (nm && *nm) snprintf(nmb, sizeof nmb, " \"%s\"", nm);   // (meta.json's name and driverVersion)
    char libdir[1024] = "", dir[1024]; Dl_info di;
    if (dladdr((void *)vkdrv_open_custom, &di) && di.dli_fname) { snprintf(libdir, sizeof libdir, "%s", di.dli_fname); char *e = strrchr(libdir, '/'); if (e) e[1] = 0; }   // the app's native library folder (the hook libraries)
    snprintf(dir, sizeof dir, "%s", drv); char *name = strrchr(dir, '/');
    void *at = dlopen("libadrenotools.so", RTLD_NOW);
    typedef void *(*open_fn)(int, int, const char *, const char *, const char *, const char *, const char *, void **);
    open_fn op = at ? (open_fn)dlsym(at, "adrenotools_open_libvulkan") : NULL;
    if (op && name) {
        char *lib = name + 1; *name = 0;   // folder / library name
        char ddir[1030]; snprintf(ddir, sizeof ddir, "%s/", dir);
        void *h = op(RTLD_NOW, 1 /* ADRENOTOOLS_DRIVER_CUSTOM */, NULL, libdir, ddir, lib, NULL, NULL);
        if (h) { *how = "custom driver (libadrenotools)"; if (log) log("Vulkan driver %s%s (opened through libadrenotools)%s", drv, nmb, sh); return h; }
    }
    if (at) { dlclose(at); at = NULL; }   // (its hooks are not wanted by a library opened directly)
    void *h = dlopen(drv, RTLD_NOW | RTLD_GLOBAL);
    if (h && vkdrv_gipa(h)) { *how = "custom driver (opened directly)"; if (log) log("Vulkan driver %s%s (opened directly; libadrenotools %s)%s", drv, nmb, op ? "failed" : "missing", sh); return h; }
    // why, in the player's terms where it can be told: a library on shared storage (Android lets an app load code only from its own storage: env.txt edited by hand),
    //   a library opened that has no loader entry point (an Android HAL-only driver: Turnip, Qualcomm's and Samsung's builds export HMI alone, so only adrenotools can
    //   load them), else the linker's own words (a missing dependency, another processor's library)
    char why[600];
    if (!strncmp(drv, "/storage/", 9) || !strncmp(drv, "/sdcard/", 8) || !strncmp(drv, "/mnt/", 5)) snprintf(why, sizeof why, "it is on shared storage, where Android lets no app load a driver from");
    else if (h) snprintf(why, sizeof why, "it has no Vulkan loader entry point (a driver only Android's own loader can open, through libadrenotools, which %s)", op ? "failed" : "is missing from this build");
    else { const char *e = dlerror(); snprintf(why, sizeof why, "libadrenotools %s, directly: %s", op ? "failed" : "missing", e ? e : "?"); }
    *how = "the system driver (the custom one could not be opened)";
    if (log) log("[RED] Vulkan driver %s%s could not be opened (%s): the system driver is used", drv, nmb, why);
    { char t[800]; snprintf(t, sizeof t, "the driver package could not be opened (%s): the system driver is used", why); vkdrv_not_loaded(t); }   // (h stays loaded: closing a driver is not safe)
#else
    (void)log;
#endif
    return NULL;
}
// The VkDriverId a package's kind reports: DM_VK_DRIVER_ID (DriverPackages.java, from its meta.json) when set, else from the library's and folder's names
//   (Mesa Turnip 18, PanVK 20, RADV 3); -1: the name does not say (Qualcomm's or Samsung's own builds report the same ID as the phone's driver)
static inline int vkdrv_has(const char *s, const char *w) {   // w (lower case) in s, any case (strcasestr is a GNU extension not every file here asks for)
    for (; *s; s++) { size_t i = 0; while (w[i] && s[i] && (s[i] | 0x20) == w[i]) i++; if (!w[i]) return 1; }
    return 0;
}
static inline int vkdrv_want_id(const char *drv) {
    const char *e = getenv("DM_VK_DRIVER_ID"); if (e && *e) return atoi(e);
    if (!drv) return -1;
    return vkdrv_has(drv, "turnip") || vkdrv_has(drv, "freedreno") ? 18 : vkdrv_has(drv, "panvk") || vkdrv_has(drv, "panfrost") ? 20
         : vkdrv_has(drv, "radv") || vkdrv_has(drv, "radeon") ? 3 : -1;
}
// After the device is made: whether the chosen package is what answers. fn: a device function the driver gave through vkGetDeviceProcAddr (Android's loader hands
//   those out from the driver itself), driver_id: the device's VkDriverId or -1. NULL: the package answers (or nothing says otherwise); else why not, and *from the
//   library fn is in. libadrenotools loads the phone's own driver without a word when the package fails inside it (logcat "hook failed: ... falling back!": a
//   Qualcomm package needing an allocator the Galaxy Z Fold4 does not have, Paldea's report), and the log said "a driver package" while the phone's own ran the game
static inline const char *vkdrv_pkg_wrong(const void *fn, int driver_id, const char **from) {
    static const char *dummy; if (!from) from = &dummy; *from = NULL;
#ifdef __ANDROID__
    const char *drv = getenv("DM_VK_DRIVER"); if (!drv || !*drv) return NULL;
    Dl_info di; const char *lib = fn && dladdr(fn, &di) && di.dli_fname ? di.dli_fname : NULL; *from = lib;
    struct stat a, b; int same = lib && !stat(lib, &a) && !stat(drv, &b) && a.st_dev == b.st_dev && a.st_ino == b.st_ino;
    int sys = lib && !same && (!strncmp(lib, "/vendor/", 8) || !strncmp(lib, "/system/", 8) || !strncmp(lib, "/odm/", 5) || !strncmp(lib, "/apex/", 6));
    int want = vkdrv_want_id(drv);
    if (sys) return "the phone's own driver answered";
    if (want >= 0 && driver_id >= 0 && driver_id != want) return "not the package's kind of driver";
#else
    (void)fn; (void)driver_id;
#endif
    return NULL;
}
// "<base>_package" with a driver package chosen, else <base>: a crash marker per driver kind, so a crash on a package does not change the phone's own driver's start
static inline const char *vkdrv_mark(char *out, size_t n, const char *base) { snprintf(out, n, "%s%s", base, vkdrv_custom() ? "_package" : ""); return out; }
