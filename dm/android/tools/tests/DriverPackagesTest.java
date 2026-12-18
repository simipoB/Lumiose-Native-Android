// DriverPackages' choices that need no Android (t_driver_packages_java.sh): the phone's GPU family (familyOf: by the engine's GPU name, the GPU's kernel device, the
//   chip), what a package is for (kindOf) and the VkDriverId its kind reports (driverId), meta.json's fields as the packages write them (field: strings, numbers, a
//   field left out), and which library of a package is the driver (library: libraryName as written or in another case, a package of several libraries without a
//   meta.json). The meta.json texts below are those of the packages checked on 12-17 (K11MCH1 / StevenMXZ / MrPurple Turnip, K11MCH1's Qualcomm 840, FristOneRR /
//   faux123 PanVK, JimVulkan's RADV for Xclipse, a Samsung Xclipse 940 build). [folder]: unpacked packages, one a subfolder, to list what the app would make of each
package com.nxnative;

import java.io.File;
import java.io.FileWriter;
import java.io.IOException;

public class DriverPackagesTest {
    static int checks, fails;
    static void check(boolean ok, String what) { checks++; if (!ok) fails++; System.out.println((ok ? "PASS " : "FAIL ") + what); }
    static File dir(File root, String name, String meta, String... libs) throws IOException {
        File d = new File(root, name); d.mkdirs();
        if (meta != null) try (FileWriter w = new FileWriter(new File(d, "meta.json"))) { w.write(meta); }
        for (String l : libs) try (FileWriter w = new FileWriter(new File(d, l))) { w.write("x"); }
        return d;
    }
    public static void main(String[] args) throws IOException {
        // the GPU family
        check("adreno".equals(DriverPackages.familyOf("Adreno (TM) 830", "SM8750", false, false)), "Adreno 830 by its name");
        check("adreno".equals(DriverPackages.familyOf("Turnip Adreno (TM) 740", "", false, false)), "a Turnip build's GPU name: Adreno");
        check("mali".equals(DriverPackages.familyOf("Mali-G715", "", false, false)) && "mali".equals(DriverPackages.familyOf("Immortalis-G925 MC12", "", false, false)), "Mali / Immortalis by name");
        check("xclipse".equals(DriverPackages.familyOf("Samsung Xclipse 940", "s5e9945", false, false)), "Xclipse 940 by name");
        check("xclipse".equals(DriverPackages.familyOf("AMD Radeon (RADV VANGOGHLITE)", "", false, false)), "a RADV GPU name: Xclipse");
        check("powervr".equals(DriverPackages.familyOf("PowerVR B-Series BXM-8-256", "", false, false)) && "powervr".equals(DriverPackages.familyOf("IMG DXT-48-1536", "", false, false)), "PowerVR / IMG by name");
        check("adreno".equals(DriverPackages.familyOf("", "", true, false)) && "mali".equals(DriverPackages.familyOf("", "", false, true)), "before the first start: the GPU's kernel device");
        check("adreno".equals(DriverPackages.familyOf("", "SM8650", false, false)) && "xclipse".equals(DriverPackages.familyOf("", "s5e9945", false, false))
              && "xclipse".equals(DriverPackages.familyOf("", "s5e8845", false, false)) && "mali".equals(DriverPackages.familyOf("", "s5e8835", false, false))
              && "mali".equals(DriverPackages.familyOf("", "zuma", false, false)), "before the first start: the chip (Snapdragon, Exynos 2400 / 1480 Xclipse, Exynos 1380 Mali, Tensor G3)");
        check("".equals(DriverPackages.familyOf("", "MT6985", false, false)) && "".equals(DriverPackages.familyOf("", "", false, false)), "MediaTek by chip, or nothing known: not known (no refusal)");
        check(!"mali".equals(DriverPackages.familyOf("Normalized GPU", "", false, false)), "\"mali\" only as a word");

        // what a package is for, and its driver ID
        String turnipK11 = "{\"schemaVersion\":1,\"name\":\"Mesa Turnip driver v26.0.0 - R8\",\"author\":\"KIMCHI\",\"packageVersion\":\"1\",\"vendor\":\"Mesa\",\"driverVersion\":\"Vulkan 1.4.335\",\"minApi\":27,\"libraryName\":\"vulkan.ad07xx.so\"}";
        String purple = "{\"schemaVersion\":1,\"name\":\"Turnip Adreno Driver T31v2 (@Mr_Purple_666)\",\"vendor\":\"Mesa\",\"driverVersion\":\"27.0.0-T31v2-1.4.368\",\"minApi\":30,\"libraryName\":\"vulkan.purple.so\"}";
        String qcom = "{\"schemaVersion\":1,\"name\":\"Qualcomm Adreno 840\",\"author\":\"Hugo\",\"vendor\":\"Qualcomm\",\"driverVersion\":\"Vulkan 1.4\",\"minApi\":35,\"libraryName\":\"vulkan.adreno.so\"}";
        String frr = "{\"schemaVersion\":1,\"name\":\"FristOneRR v4.0.1 (Mesa 27.0.0)\",\"vendor\":\"Mesa\",\"minApi\":28,\"libraryName\":\"libvulkan_panfrost.so\"}";
        String radv = "{\"schemaVersion\":1,\"name\":\"RADV Xclipse (Mesa 27.0.0-devel-1fb017b)\",\"vendor\":\"Mesa\",\"driverVersion\":\"Vulkan 1.4.368\",\"minApi\":34,\"libraryName\":\"vulkan.radeon.so\"}";
        String sec = "{\"schemaVersion\": 1, \"name\": \"Samsung Exynos 2400 Xclipse 940 Driver R1\", \"author\": \"Samsung / extracted by Alvaro\", \"vendor\": \"SAMSUNG\", \"driverVersion\": \"S926BXXSFDZE1\", \"libraryName\": \"vulkan.samsung.so\"}";
        check("adreno".equals(DriverPackages.kindOf("vulkan.ad07xx.so", turnipK11, "Turnip_v26")) && "18".equals(DriverPackages.driverId("vulkan.ad07xx.so", turnipK11)), "K11MCH1 Turnip: Adreno, ID 18");
        check("adreno".equals(DriverPackages.kindOf("libvulkan_freedreno.so", "", "")) && "18".equals(DriverPackages.driverId("libvulkan_freedreno.so", "")), "StevenMXZ Turnip by its library alone: Adreno, ID 18");
        check("adreno".equals(DriverPackages.kindOf("vulkan.purple.so", purple, "x")) && "18".equals(DriverPackages.driverId("vulkan.purple.so", purple)), "MrPurple's Turnip (vulkan.purple.so): by meta.json's name");
        check("adreno".equals(DriverPackages.kindOf("vulkan.adreno.so", qcom, "x")) && "".equals(DriverPackages.driverId("vulkan.adreno.so", qcom)), "Qualcomm's own build: Adreno, no Mesa ID (the engine goes by the library)");
        check("mali".equals(DriverPackages.kindOf("libvulkan_panfrost.so", frr, "x")) && "20".equals(DriverPackages.driverId("libvulkan_panfrost.so", frr)), "PanVK: Mali, ID 20");
        check("xclipse".equals(DriverPackages.kindOf("vulkan.radeon.so", radv, "x")) && "3".equals(DriverPackages.driverId("vulkan.radeon.so", radv)), "RADV for Xclipse: Xclipse, ID 3");
        check("xclipse".equals(DriverPackages.kindOf("vulkan.samsung.so", sec, "x")) && "".equals(DriverPackages.driverId("vulkan.samsung.so", sec)), "Samsung's own Xclipse build: Xclipse, no Mesa ID");
        check("".equals(DriverPackages.kindOf("vulkan.custom.so", "{\"name\":\"My driver\"}", "pkg")), "a package that does not say what it is for: no kind (allowed, unchecked)");

        // meta.json's fields
        check("27".equals(DriverPackages.field(turnipK11, "minApi")) && "vulkan.ad07xx.so".equals(DriverPackages.field(turnipK11, "libraryName")), "a number and a string");
        check("".equals(DriverPackages.field(sec, "minApi")) && "Samsung Exynos 2400 Xclipse 940 Driver R1".equals(DriverPackages.field(sec, "name")), "a field left out (Samsung's packages): empty; spaces after the colon");
        check("vulkan.samsung.so".equals(DriverPackages.field("{\"nramv\": {\"libraryName\": \"libnramv.so\"}, \"layers\": [{\"libraryName\": \"x.so\"}], \"libraryName\": \"vulkan.samsung.so\"}", "libraryName")),
              "MdiEx's nested libraryName fields: the top-level one");
        check("a \\\"b\\\"".equals(DriverPackages.field("{\"name\":\"a \\\"b\\\"\"}", "name")), "a quoted quote inside a value");

        // which library is the driver
        File root = new File(System.getProperty("java.io.tmpdir"), "dpt" + System.nanoTime()); root.mkdirs();
        check("vulkan.adreno.so".equals(DriverPackages.library(dir(root, "q", qcom, "vulkan.adreno.so", "notgsl.so", "notadreno_utils.so", "notllvm-glnext.so", "notllvm-qgl.so"))), "Qualcomm's package of five libraries: meta.json's");
        check("vulkan.ad07XX.so".equals(DriverPackages.library(dir(root, "w", "{\"libraryName\":\"vulkan.ad07xx.so\"}", "vulkan.ad07XX.so"))), "libraryName in another case than the file: the file found");
        check("libvulkan_freedreno.so".equals(DriverPackages.library(dir(root, "n", null, "libvulkan_freedreno.so", "libhelper.so"))), "no meta.json, two libraries: the one named like a driver");
        check("x.so".equals(DriverPackages.library(dir(root, "o", null, "x.so"))), "no meta.json, one library: that one");
        check(DriverPackages.library(dir(root, "e", "{\"libraryName\":\"missing.so\"}", "other.so", "more.so")) == null, "libraryName naming no file, two others: not a package");
        check(DriverPackages.isTurnip(new File(dir(root, "p", purple, "vulkan.purple.so"), "vulkan.purple.so").getPath()) && !DriverPackages.isTurnip(new File(new File(root, "q"), "vulkan.adreno.so").getPath()),
              "Turnip options: for MrPurple's Turnip, not for Qualcomm's own build");
        check("elf".equals(DriverPackages.libProblem(new File(new File(root, "o"), "x.so"))), "a library that is not ELF: refused");
        DriverPackages.deleteTree(root);

        if (args.length > 0) {   // unpacked packages: what the app makes of each (no checks: a list to read)
            File[] ds = new File(args[0]).listFiles(); if (ds != null) for (File d : ds) if (d.isDirectory()) {
                String lib = DriverPackages.library(d), m = DriverPackages.meta(d);
                System.out.println("  " + d.getName() + ": library " + lib + ", for " + DriverPackages.kindOf(lib, m, d.getName()) + ", driver ID " + DriverPackages.driverId(lib, m)
                                   + ", minApi " + DriverPackages.field(m, "minApi") + ", name " + DriverPackages.field(m, "name") + ", Turnip options " + (lib != null && DriverPackages.isTurnip(new File(d, lib).getPath()))
                                   + ", library check " + (lib == null ? "-" : String.valueOf(DriverPackages.libProblem(new File(d, lib)))));
            }
        }
        System.out.println(checks + " checks, " + fails + " failed");
        System.exit(fails == 0 ? 0 : 1);
    }
}
