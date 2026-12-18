// The Vulkan driver the game uses: the phone's own (the default, and what every game falls back to), or a driver package the player chose for speed or for a drawing
// problem: a .zip with meta.json naming the library, as emulators use (Mesa Turnip for Adreno, Mesa PanVK for Mali, RADV or Samsung's own newer build for Xclipse),
// unpacked into the app's private storage (Android lets an app load code only from there; vk_driver_open.h opens it through libadrenotools, else directly). The choice is
// the phone's, so it goes to every game's env.txt, and each game's pipeline cache and driver check are dropped (made for the old driver). Used by the setup screen and
// the in-game menu. A package that fails (it does not load, the phone's own driver answers in its place, it closes two starts in a row, or the driver check finds no
// GPU with it) is dropped by the app (drv_fallback.h, DriverCheck.java): reconcile switches every game back to the phone's own driver and keeps why for the menu.
// The app ships no driver and downloads none: the player gets a package from its developer's own releases page (offered as links for the phone's GPU)
package com.nxnative;

import android.content.Context;
import android.net.Uri;
import java.io.*;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

final class DriverPackages {
    private DriverPackages() { }
    static final String TURNIP_RELEASES = "https://github.com/StevenMXZ/Adreno-Tools-Drivers/releases";
    static final String RADV_XCLIPSE_RELEASES = "https://github.com/JimVulkan/radv-xclipse/releases";
    static final String PANVK_RELEASES = "https://github.com/FristOneRR/FristOneRR-Panvk-Driver/releases";
    static final String PANVK_FAUX_RELEASES = "https://github.com/faux123/panvk-faux123-driver-pixel7/releases/latest";   // (the Mali-G710 repository; the package is the same in all four)
    // the env.txt keys a choice writes (every game): the library, its sha256, meta.json's name and version, the VkDriverId its kind reports (vk_driver_open.h
    //   vkdrv_want_id: Mesa's own drivers only), and why the last package was dropped (shown in the menu until the player chooses again)
    static final String KEY = "DM_VK_DRIVER", SHA = "DM_VK_DRIVER_SHA256", NAME = "DM_VK_DRIVER_NAME", ID = "DM_VK_DRIVER_ID", FAILED = "DM_VK_DRIVER_FAILED";

    static File root(Context c) { return new File(c.getFilesDir(), "drivers"); }
    // every game's folder (the driver is the phone's): its env.txt and pipeline cache
    private static List<File> gameDirs(Context c) {
        List<File> out = new ArrayList<>(); List<String[]> gs = GameSettings.games(c);
        for (int i = 0; i < gs.size(); i++) out.add(i == 0 ? GameSettings.root(c) : new File(GameSettings.root(c), gs.get(i)[0]));
        return out;
    }
    // (driver_failed / driver_crashes: drv_fallback.h's marks for the package now replaced; a choice starts over)
    private static void setAll(Context c, String key, String value) {
        for (File d : gameDirs(c)) { d.mkdirs(); GameSettings.setIn(new File(d, "env.txt"), key, value); new File(d, "vk_pipeline_cache.bin").delete(); DriverCheck.forget(d);
            new File(d, "driver_failed").delete(); new File(d, "driver_crashes").delete(); }
    }
    static String current(Context c) { return GameSettings.get(c, KEY); }
    static String label(String lib) { if (lib == null || lib.isEmpty()) return "the phone's own driver"; File f = new File(lib); return f.getParentFile().getName() + " (" + f.getName() + ")"; }
    static void useSystem(Context c) { for (String k : new String[] { KEY, SHA, NAME, ID, FAILED }) setAll(c, k, ""); }
    // this phone's GPU as the engine wrote it (gpu.txt, lower case; empty before the first start)
    static String gpu(Context c) { try (BufferedReader r = new BufferedReader(new FileReader(new File(GameSettings.dir(c), "gpu.txt")))) { String l = r.readLine(); return l == null ? "" : l.toLowerCase(Locale.ROOT); } catch (IOException e) { return ""; } }

    // ---- what fits this phone ----
    // The GPU family: "adreno", "mali", "xclipse", "powervr", or "" (not known). By the engine's GPU name (gpu.txt) first; before the first start by the GPU's kernel
    //   device (/dev/kgsl-3d0: Adreno, /dev/mali0: Mali's kbase, as PPSSPP and Dolphin tell them apart), then the chip (Build.SOC_MODEL: Snapdragon; the Exynos with
    //   Xclipse; Google's Tensor G1-G4 with Mali). MediaTek stays unknown by chip: most have a Mali, some a PowerVR
    static String family(Context c) {
        String soc = android.os.Build.VERSION.SDK_INT >= 31 ? android.os.Build.SOC_MODEL : "";
        return familyOf(gpu(c), soc, new File("/dev/kgsl-3d0").exists(), new File("/dev/mali0").exists());
    }
    static String familyOf(String gpu, String soc, boolean kgsl, boolean mali0) {   // (no Android: tested on a desktop JVM, DriverPackagesTest)
        String g = gpu == null ? "" : gpu.toLowerCase(Locale.ROOT), s = soc == null ? "" : soc.toLowerCase(Locale.ROOT);
        if (g.contains("adreno")) return "adreno";
        if (g.matches(".*\\b(mali|immortalis)\\b.*")) return "mali";
        if (g.contains("xclipse") || g.contains("radv")) return "xclipse";   // (RADV names the GPU by AMD's code name: only Xclipse phones run it)
        if (g.contains("powervr") || g.matches(".*\\bimg\\b.*")) return "powervr";
        if (kgsl) return "adreno";
        if (mali0) return "mali";
        if (s.matches("(sm|sdm|qcs|qcm)\\d.*")) return "adreno";
        if (s.matches("s5e(9925|9945|9955|9965|8845|8855|8865).*") || s.matches("exynos ?(2200|2400|2500|2600|1480|1580|1680).*")) return "xclipse";
        if (s.matches("(s5e|exynos).*") || s.matches("(gs101|gs201|zuma|zumapro|tensor ?g[1-4]).*")) return "mali";
        return "";
    }
    // What a package is for, from its library's name, then meta.json's name / vendor / description, then its folder's: "adreno" (Turnip, Qualcomm's own builds),
    //   "mali" (PanVK), "xclipse" (RADV for Xclipse, Samsung's own builds), or "" (it does not say: allowed, with no check)
    static String kindOf(String lib, String meta, String folder) {
        for (String s : new String[] { lib, meta, folder }) {
            String t = s == null ? "" : s.toLowerCase(Locale.ROOT);
            if (t.matches(".*(turnip|freedreno|adreno|qualcomm|vulkan\\.ad[0-9x]+\\.so).*")) return "adreno";
            if (t.matches(".*(panvk|panfrost|(^|[^a-z])mali([^a-z]|$)|immortalis).*")) return "mali";
            if (t.matches(".*(radv|radeon|xclipse|samsung).*")) return "xclipse";
        }
        return "";
    }
    // the VkDriverId Mesa's drivers report (Turnip 18, PanVK 20, RADV 3): the engine checks the package is what answered; "" for a vendor's own build (the same ID
    //   as the phone's driver: the engine goes by the library the functions come from)
    static String driverId(String lib, String meta) {
        String t = ((lib == null ? "" : lib) + " " + (meta == null ? "" : meta)).toLowerCase(Locale.ROOT);
        return t.matches(".*(turnip|freedreno).*") ? "18" : t.matches(".*(panvk|panfrost).*") ? "20" : t.matches(".*(radv|radeon).*") ? "3" : "";
    }
    private static String familyName(String f) { return f.equals("adreno") ? "Adreno" : f.equals("mali") ? "Mali" : f.equals("xclipse") ? "Xclipse" : f.equals("powervr") ? "PowerVR" : f; }
    // a Turnip (Mesa for Adreno) package: libvulkan_freedreno.so, or the adrenotools name vulkan.adNNN.so, or a folder named after it
    static boolean adrenoOnly(File lib) { return kindOf(lib.getName(), "", lib.getParentFile() == null ? "" : lib.getParentFile().getName()).equals("adreno"); }
    // why this package cannot drive this phone's GPU, or null: a Turnip package on a Mali / Xclipse / PowerVR phone finds no GPU (#71: every start closed at once), and
    //   the same for PanVK off Mali and RADV / Samsung's builds off Xclipse (PowerVR has no packages: any package that says what it is for is refused there)
    static String mismatch(Context c, File lib) {
        File d = lib.getParentFile(); String k = kindOf(lib.getName(), d == null ? "" : meta(d), d == null ? "" : d.getName()), f = family(c);
        if (k.isEmpty() || f.isEmpty() || k.equals(f)) return null;
        return T.t(c, "this driver is for %s GPUs, and this phone has a %s GPU", familyName(k), familyName(f));
    }
    // What makes the library unusable on any phone, or null: not a 64-bit ARM library (a 32-bit or PC build: Android cannot load it into this app), no Vulkan driver
    //   entry point at all (HMI, the Android HAL's, or a loader's vk_icdGetInstanceProcAddr / vkGetInstanceProcAddr: another library of the package was named), or
    //   meta.json's minApi above this Android (as emulators refuse it)
    static String problem(Context c, File lib) {
        String k = libProblem(lib);
        if ("elf".equals(k)) return T.t(c, "%s is not a library", lib.getName());
        if ("abi".equals(k)) return T.t(c, "%s is not built for this phone's processor (64-bit ARM)", lib.getName());
        if ("entry".equals(k)) return T.t(c, "%s is not a Vulkan driver", lib.getName());
        String min = field(meta(lib.getParentFile()), "minApi");
        try { if (!min.isEmpty() && Integer.parseInt(min.trim()) > android.os.Build.VERSION.SDK_INT) return T.t(c, "this driver needs a newer Android (API level %s)", min.trim()); } catch (NumberFormatException e) { }
        return null;
    }
    // (no Android: DriverPackagesTest) "elf": not an ELF file, "abi": not 64-bit ARM, "entry": no driver entry point; null: a library this app could load
    static String libProblem(File lib) {
        byte[] h = new byte[20];
        try (InputStream in = new FileInputStream(lib)) { if (in.read(h) < 20) h = null; } catch (IOException e) { h = null; }
        if (h == null || h[0] != 0x7f || h[1] != 'E' || h[2] != 'L' || h[3] != 'F') return "elf";
        if (h[4] != 2 || (h[18] & 0xff) != 183 || h[19] != 0) return "abi";
        if (!contains(lib, "HMI\0") && !contains(lib, "GetInstanceProcAddr\0")) return "entry";
        return null;
    }
    private static boolean contains(File f, String what) {   // (the library's text, read once in 1 MB blocks with an overlap: a name in its symbol table)
        byte[] w = what.getBytes(java.nio.charset.StandardCharsets.ISO_8859_1), b = new byte[(1 << 20) + w.length]; int keep = 0;
        try (InputStream in = new FileInputStream(f)) { int n;
            while ((n = in.read(b, keep, b.length - keep)) > 0) { int len = keep + n;
                outer: for (int i = 0; i + w.length <= len; i++) { for (int j = 0; j < w.length; j++) if (b[i + j] != w[j]) continue outer; return true; }
                keep = Math.min(w.length - 1, len); System.arraycopy(b, len - keep, b, 0, keep); } }
        catch (IOException e) { }
        return false;
    }
    // What is offered for this phone's GPU family, in a line under the choices; and the GPU families' plain names
    static String about(Context c) {
        String f = family(c);
        if (f.equals("adreno")) return T.t(c, "For Adreno 6xx, 7xx and 8xx: Mesa Turnip packages (often faster, and they fix some drawing problems). A newer Qualcomm driver package also works.");
        if (f.equals("mali")) return T.t(c, "For Mali: Mesa PanVK packages. They draw the game where Arm's own driver shows a white or black screen; on most phones they are slower.");
        if (f.equals("xclipse")) return T.t(c, "For Xclipse (Exynos 2200 and newer): Mesa RADV for Xclipse (experimental), or a newer Samsung driver package taken from newer phone firmware.");
        if (f.equals("powervr")) return T.t(c, "No driver packages exist for PowerVR GPUs yet: the phone's own driver is used.");
        return T.t(c, "Start the game once so the app knows this phone's GPU and can tell which packages fit it.");
    }

    static void use(Context c, File lib) {
        if (mismatch(c, lib) != null || problem(c, lib) != null) return;   // (the menu shows why; the engine also falls back to the phone's own driver when a driver finds no GPU)
        String sha = ""; try { sha = MaliDriver.sha256(lib); } catch (IOException e) { }   // (every package's: the log and the debug report name the exact build)
        String m = meta(lib.getParentFile()), nm = field(m, "name"), ver = field(m, "driverVersion");
        if (!ver.isEmpty() && !nm.contains(ver)) nm = (nm + " " + ver).trim();
        setAll(c, SHA, sha); setAll(c, NAME, nm); setAll(c, ID, driverId(lib.getName(), m)); setAll(c, FAILED, ""); setAll(c, KEY, lib.getPath());
    }
    // A package dropped by the engine (drv_fallback.h / dm_driver_note: driver_failed in this game's folder, its path then why) or by the driver check: every game back
    //   on the phone's own driver, why kept for the menu (DM_VK_DRIVER_FAILED). true: it switched. Called where the player looks (setup screen, menu's driver page)
    static boolean reconcile(Context c) {
        File f = new File(GameSettings.dir(c), "driver_failed"); if (!f.exists()) return false;
        String path = "", why = "";
        try (BufferedReader r = new BufferedReader(new FileReader(f))) { String l = r.readLine(); if (l != null) path = l.trim(); l = r.readLine(); if (l != null) why = l.trim(); } catch (IOException e) { }
        if (path.isEmpty() || !path.equals(current(c))) { f.delete(); return false; }   // (another package's, or the player chose since)
        dropped(c, path, why); return true;
    }
    static void dropped(Context c, String path, String why) {
        useSystem(c);
        setAll(c, FAILED, new File(path).getParentFile().getName() + ": " + why);   // (folder name: the package as the menu lists it)
    }
    static String failed(Context c) { return GameSettings.get(c, FAILED); }

    // the installed packages: { folder name, library path }
    static List<String[]> installed(Context c) {
        List<String[]> out = new ArrayList<>(); File[] ds = root(c).listFiles(); if (ds == null) return out;
        java.util.Arrays.sort(ds);
        for (File d : ds) { String lib = library(d); if (lib != null) out.add(new String[] { d.getName(), new File(d, lib).getPath() }); }
        return out;
    }
    static String meta(File dir) {
        StringBuilder sb = new StringBuilder(); File m = dir == null ? null : new File(dir, "meta.json");
        if (m != null && m.exists()) try (BufferedReader r = new BufferedReader(new InputStreamReader(new FileInputStream(m), "UTF-8"))) { String l; while ((l = r.readLine()) != null) sb.append(l).append(' '); } catch (IOException e) { }
        return sb.toString();
    }
    // a top-level meta.json field's value, string or number ("" when missing: the Xclipse packages leave out minApi and packageVersion). Top level only: MdiEx's
    //   package names its helper libraries in "libraryName" fields of its own objects ("nramv", "core", "layers") before the driver's
    static String field(String meta, String key) {
        int depth = 0;
        for (int i = 0; i < meta.length(); i++) {
            char ch = meta.charAt(i);
            if (ch == '{' || ch == '[') depth++;
            else if (ch == '}' || ch == ']') depth--;
            else if (ch == '"') {
                int e = i + 1; StringBuilder sb = new StringBuilder();
                for (; e < meta.length() && meta.charAt(e) != '"'; e++) { if (meta.charAt(e) == '\\' && e + 1 < meta.length()) e++; sb.append(meta.charAt(e)); }
                int j = e + 1; while (j < meta.length() && Character.isWhitespace(meta.charAt(j))) j++;
                boolean isKey = j < meta.length() && meta.charAt(j) == ':';
                if (isKey && depth == 1 && sb.toString().equals(key)) {
                    j++; while (j < meta.length() && Character.isWhitespace(meta.charAt(j))) j++;
                    java.util.regex.Matcher m = java.util.regex.Pattern.compile("\"((?:[^\"\\\\]|\\\\.)*)\"|(-?[0-9]+)").matcher(meta).region(j, meta.length());
                    return m.lookingAt() ? (m.group(1) != null ? m.group(1) : m.group(2)) : "";
                }
                i = e;
            }
        }
        return "";
    }
    // The library: meta.json's libraryName (as written; else the file of that name in another case), else the one .so named like a driver (vulkan.* / libvulkan*:
    //   Qualcomm's packages carry four helper libraries beside it), else the only .so
    static String library(File dir) {
        String lib = field(meta(dir), "libraryName");
        String[] so = dir.list((d, n) -> n.endsWith(".so")); if (so == null) so = new String[0];
        if (!lib.isEmpty()) { String hit = null; for (String s : so) if (s.equals(lib)) hit = s; if (hit == null) for (String s : so) if (s.equalsIgnoreCase(lib)) hit = s; if (hit != null) lib = hit; }
        if (lib.isEmpty()) { List<String> v = new ArrayList<>(); for (String s : so) if (s.startsWith("vulkan.") || s.startsWith("libvulkan")) v.add(s);
            if (v.size() == 1) lib = v.get(0); else if (so.length == 1) lib = so[0]; }
        return !lib.isEmpty() && new File(dir, lib).exists() ? lib : null;
    }
    private static boolean arm64(File f) {
        byte[] h = new byte[20]; try (InputStream in = new FileInputStream(f)) { if (in.read(h) < 20) return false; } catch (IOException e) { return false; }
        return h[0] == 0x7f && h[1] == 'E' && h[4] == 2 && (h[18] & 0xff) == 183 && h[19] == 0;
    }
    // a package from the file picker: unpacked, checked, made the driver; returns what to tell the player (in their language)
    static String install(Context c, Uri u, String name) {
        File dir = new File(root(c), name.replaceAll("[^A-Za-z0-9._-]", "_").replaceAll("\\.zip$", ""));
        try {
            deleteTree(dir); dir.mkdirs();
            java.security.MessageDigest zmd; try { zmd = java.security.MessageDigest.getInstance("SHA-256"); } catch (java.security.NoSuchAlgorithmException e) { throw new IOException(e); }
            try (java.security.DigestInputStream zd = new java.security.DigestInputStream(new BufferedInputStream(c.getContentResolver().openInputStream(u)), zmd);
                 ZipInputStream z = new ZipInputStream(zd)) { ZipEntry e; byte[] b = new byte[1 << 16];
                while ((e = z.getNextEntry()) != null) {
                    // flat, by file name (no path from the zip reaches the disk); macOS's resource forks (__MACOSX/, ._name) left out: they would pass for a second library
                    if (e.isDirectory() || e.getName().startsWith("__MACOSX/")) continue; String n = new File(e.getName()).getName(); if (n.startsWith("._") || n.isEmpty()) continue;
                    File out = new File(dir, n), tmp = new File(dir, n + ".part");
                    try (OutputStream o = new FileOutputStream(tmp)) { int k; while ((k = z.read(b)) > 0) o.write(b, 0, k); }
                    // a name twice (a zip with an arm64-v8a and an armeabi-v7a folder): the 64-bit ARM library kept, whichever came first
                    if (out.exists() && n.endsWith(".so") && arm64(out) && !arm64(tmp)) tmp.delete(); else { out.delete(); tmp.renameTo(out); } }
                while (zd.read(b) > 0) { } }   // the zip's central directory too: the digest covers the whole file
            String zipSha = MaliDriver.hex(zmd.digest()), lib = library(dir);
            if (lib == null) { deleteTree(dir); return T.t(c, "%s is not a driver package (no meta.json naming its library)", name); }
            File so = new File(dir, lib); String note = "";
            String bad = problem(c, so);
            if (bad != null) { deleteTree(dir); return T.t(c, "Driver %s not installed: %s. The phone's own driver stays.", name, bad); }
            if (MaliDriver.isPanvk(lib)) {   // a PanVK (Mali) package: named when it is a known build, else a warning with its digest
                String known = MaliDriver.known(zipSha, MaliDriver.sha256(so));
                note = known != null ? "\n" + T.t(c, "Verified: %s (SHA-256 matches the release).", known)
                     : "\n" + T.t(c, "Not a known PanVK release (SHA-256 %s…): download drivers only from the developer's own Releases page (FristOneRR or faux123).", zipSha.substring(0, 16));
            }
            String why = mismatch(c, so);
            if (why != null) return T.t(c, "Driver %s installed, but not used: %s. The phone's own driver stays.", name, why);
            use(c, so);
            return T.t(c, "Driver %s installed: it is used from the next start. If the game does not start with it, the app goes back to the phone's own driver by itself.", name) + note;
        } catch (IOException e) { return T.t(c, "Could not read %s: %s", name, String.valueOf(e.getMessage())); }
    }
    // where this phone's GPU gets a replacement driver: { label, url }, or null when none supports it (gpu: the engine's gpu.txt, else the chip family)
    static String[] source(Context c) { return source(c, gpu(c)); }
    static String[] source(Context c, String gpu) { return sourceFor(gpu, GameSettings.profile(c)[0], android.os.Build.VERSION.SDK_INT); }   // (gpu in lower case)
    // Bifrost / Valhall Malis FristOneRR's PanVK supports. The model number ends there: Mali-G72 is one, Mali-G720 / G725 are not (CSF Malis: faux123's, below)
    static boolean panvkBifrost(String gpu) { return gpu.matches(".*mali-g(57|68|77|78|52|72|76)([^0-9].*)?"); }
    // the same without Android (MaliLadderTest): gpu in lower case, fam the chip family (GameSettings.profile), sdk Android's version
    static String[] sourceFor(String gpu, String fam, int sdk) {
        if (gpu.contains("adreno") || (gpu.isEmpty() && fam.startsWith("sd"))) {   // the Turnip build for this Adreno: Gen8 for the 8xx series (8 Elite), the R builds for 6xx / 7xx
            boolean a8 = gpu.matches(".*adreno[^0-9]*8[0-9][0-9].*");
            return new String[] { "Get Turnip for Adreno (StevenMXZ's releases: pick a " + (a8 ? "\"Turnip Gen8\" build for this Adreno 8xx)" : "\"Turnip v…-R\" build)"), TURNIP_RELEASES }; }
        if (panvkBifrost(gpu)) return new String[] { "Get PanVK for Mali (FristOneRR's releases)", PANVK_RELEASES };
        // the CSF Malis (G610 / G615 / G620 / G710 / G715 / G720 / G725, Immortalis-G715 / G720 / G925): faux123's PanVK, the build that draws the game where Arm's own
        //   driver drew it white (#47 Mali-G615 MC6, #111 Immortalis-G925). (An earlier PanVK on a G615 gave a black picture at 0 fps, #71)
        if (gpu.matches(".*(mali|immortalis)-g(610|615|620|710|715|720|725|925)([^0-9].*)?")) return new String[] { "Get PanVK for Mali (faux123's releases)", PANVK_FAUX_RELEASES };
        // Mesa RADV built for Samsung's Xclipse (JimVulkan's radv-xclipse): Xclipse 920 / 940 / 530 / 540 / 550 / 950 / 960, Android 14 and newer; its zip (meta.json naming
        //   vulkan.radeon.so) installs as any package here. Not yet tried with this app: offered as experimental (#76 asked for it on an Xclipse 530)
        if (gpu.matches(".*xclipse[^0-9]*(920|940|530|540|550|950|960).*") && sdk >= 34)
            return new String[] { "Get RADV for Xclipse (JimVulkan's releases; experimental with this app)", RADV_XCLIPSE_RELEASES };
        return null;
    }
    // Mesa Turnip's own switches (TU_DEBUG, read by the driver from the environment: env.txt), offered while a Turnip package is the driver. They do on any Turnip build
    // what patched variants bake in (StevenMXZ's force_sysmem patch is TU_DEBUG=sysmem)
    static final String[][] TURNIP_OPTIONS = { { "sysmem", "Render to memory (fixes flicker / corrupted frames from tiled rendering; slower)" },
        { "noubwc", "No framebuffer compression (UBWC: fixes corrupted or striped textures)" }, { "nolrz", "No early depth rejection (LRZ: fixes some depth glitches)" } };
    static boolean isTurnip(String lib) {   // (Mesa Turnip itself, by its name or meta.json's: not Qualcomm's own build, which has no TU_DEBUG)
        if (lib == null || lib.isEmpty()) return false; File f = new File(lib), d = f.getParentFile();
        return driverId(f.getName() + " " + (d == null ? "" : d.getName()), d == null ? "" : meta(d)).equals("18"); }
    static java.util.Set<String> turnipOptions(Context c) { java.util.Set<String> s = new java.util.LinkedHashSet<>(); for (String o : GameSettings.get(c, "TU_DEBUG").split(",")) if (!o.isEmpty()) s.add(o); return s; }
    static void setTurnipOptions(Context c, java.util.Set<String> s) { setAll(c, "TU_DEBUG", String.join(",", s)); }
    static void deleteTree(File f) { File[] k = f.listFiles(); if (k != null) for (File x : k) deleteTree(x); f.delete(); }
}
