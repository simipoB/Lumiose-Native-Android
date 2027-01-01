// tex_prefill: the game's BC textures converted once at setup, for GPUs without BC (Mali, Xclipse), into one pack the texture cache reads first (tex_cache.c
// tex_pre_*). Without it each texture is converted when the game first loads it: on a Mali-G57 the GPU converter (bc_gpu.c) managed about 3 MB/s, so an area's
// 7-13 MB of new textures stopped the picture for 2-6 s (a player's Scarlet log, paldea-33 l1.txt, 12-14).
//   Every Sword / Shield pack (*.gfpak) under the RomFS is read (and the loose .bntx, .ptcl and .arc files, which hold BNTX uncompressed), each BNTX texture's levels laid out linearly (nvn_deswizzle, as the engine does at upload), keyed
//   as the engine keys them (tex_cache_key: the blocks, the kind, the size) and converted by the engine's own encoders (bc_transcode_image, the same output the GPU
//   converter is checked against), each distinct level once. A texture whose file layout is not the one nvn_tex_layout gives is left out (the engine converts it
//   at upload as before); so is anything other than a plain 2D texture.
//   The pack (DMTP): a 64-byte header, the converted levels one after another (16-byte aligned), then the index, sorted by key: { key, offset, size }.
//   tex_prefill (--romfs <dir> | --stdin) --out <file> [--gpu-check] [--astc 0|1] [--fast 0|1] [--threads N] [--top-skip N] [--max-mb N]
//     --gpu-check: the phone's Vulkan driver asked first: exit 4 (nothing written) where it has BC textures, exit 6 where it has none but the engine decodes them (PowerVR,
//       the Mali-G615 on Arm's driver before r49, DM_VK_BC_TRANSCODE=off: vk_quirks.h gpu_bc_decoded, the engine's own question); its ASTC sets --astc
//     --astc: the GPU has ASTC (part of the key: BC7 goes to ASTC there); --top-skip N: level 0 left out of textures N texels or more on a side (the engine's
//     DM_NR_TEX_LOD=1 never uploads it); --max-mb: stop adding once the pack holds this much. Progress on stdout ("PROGRESS <packs done>/<packs>", as the setup screen reads it), figures at the end
#include "nvn_deswizzle.h"
#include "../nvn/nvn_tex.h"
#include "nvn_fmt_vk.h"
#include "etc_encode.h"
#include "tex_cache.h"
#include "../nvn/vk_quirks.h"
#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>
#include <dlfcn.h>
#include <vulkan/vulkan.h>

#define U16(p, o) (*(const uint16_t *)((const uint8_t *)(p) + (o)))
#define U32(p, o) (*(const uint32_t *)((const uint8_t *)(p) + (o)))
#define U64(p, o) (*(const uint64_t *)((const uint8_t *)(p) + (o)))
enum { NVN_TARGET_2D = 1 };

// ---------- inputs ----------
static char **g_files; static int g_nfiles, g_cap_files;
static void walk(const char *d, int depth) {
    DIR *dp = depth < 24 ? opendir(d) : NULL; if (!dp) return; struct dirent *e; char p[2048]; struct stat st;
    while ((e = readdir(dp))) {
        if (e->d_name[0] == '.') continue; snprintf(p, sizeof p, "%s/%s", d, e->d_name); if (stat(p, &st)) continue;
        if (S_ISDIR(st.st_mode)) { walk(p, depth + 1); continue; }
        size_t n = strlen(e->d_name); const char *x = strrchr(e->d_name, '.');   // (packs, and the files that hold BNTX as they are: loose .bntx, effects .ptcl, UI layouts .arc)
        if (!x || (strcmp(x, ".gfpak") && strcmp(x, ".bntx") && strcmp(x, ".ptcl") && strcmp(x, ".arc"))) continue; (void)n;
        if (g_nfiles == g_cap_files) { g_cap_files = g_cap_files ? g_cap_files * 2 : 1024; g_files = realloc(g_files, sizeof *g_files * g_cap_files); }
        g_files[g_nfiles++] = strdup(p);
    }
    closedir(dp);
}
// LZ4 block (no frame, the size known): 0 on success
static int lz4_block(const uint8_t *s, size_t sn, uint8_t *d, size_t dn) {
    size_t i = 0, o = 0;
    while (i < sn) {
        unsigned tok = s[i++]; size_t lit = tok >> 4;
        if (lit == 15) { unsigned b; do { if (i >= sn) return 1; b = s[i++]; lit += b; } while (b == 255); }
        if (i + lit > sn || o + lit > dn) return 1; memcpy(d + o, s + i, lit); i += lit; o += lit;
        if (i >= sn) break;   // (the last sequence has literals only)
        if (i + 2 > sn) return 1; size_t off = s[i] | s[i + 1] << 8; i += 2; if (!off || off > o) return 1;
        size_t ml = (tok & 15) + 4; if ((tok & 15) == 15) { unsigned b; do { if (i >= sn) return 1; b = s[i++]; ml += b; } while (b == 255); }
        if (o + ml > dn) return 1; for (size_t k = 0; k < ml; k++, o++) d[o] = d[o - off];
    }
    return o != dn;
}

// ---------- BNTX format → NVN format (nn::gfx's ImageFormat: type << 8 | channel type), the BC ones only ----------
static int nvn_of_gfx(uint32_t f) {
    switch (f) {
    case 0x1a01: return 0x42; case 0x1a06: return 0x46; case 0x1b01: return 0x43; case 0x1b06: return 0x47; case 0x1c01: return 0x44; case 0x1c06: return 0x48;
    case 0x1d01: return 0x49; case 0x1d02: return 0x4a; case 0x1e01: return 0x4b; case 0x1e02: return 0x4c;
    case 0x1f05: return 0x4f; case 0x1f0a: return 0x50; case 0x2001: return 0x4d; case 0x2006: return 0x4e;
    }
    return 0;
}

// ---------- the keys already in the pack (open addressing; key 0 is never stored: a real key of 0 is simply converted again) ----------
static uint64_t *g_set; static size_t g_set_cap, g_set_n; static pthread_mutex_t g_set_mu = PTHREAD_MUTEX_INITIALIZER;
static int set_add(uint64_t k) {   // 1: new
    if (!k) return 1;
    pthread_mutex_lock(&g_set_mu);
    if ((g_set_n + 1) * 2 > g_set_cap) {
        size_t nc = g_set_cap ? g_set_cap * 2 : 1 << 16; uint64_t *ns = calloc(nc, 8);
        for (size_t i = 0; i < g_set_cap; i++) if (g_set[i]) { size_t j = g_set[i] & (nc - 1); while (ns[j]) j = (j + 1) & (nc - 1); ns[j] = g_set[i]; }
        free(g_set); g_set = ns; g_set_cap = nc;
    }
    size_t j = k & (g_set_cap - 1); int add = 1;
    while (g_set[j]) { if (g_set[j] == k) { add = 0; break; } j = (j + 1) & (g_set_cap - 1); }
    if (add) { g_set[j] = k; g_set_n++; }
    pthread_mutex_unlock(&g_set_mu); return add;
}

// ---------- the pack being written ----------
typedef struct { uint64_t key, off; uint32_t size, pad; } pent;
static FILE *g_out; static uint64_t g_off = 64; static pent *g_idx; static size_t g_nidx, g_cap_idx; static pthread_mutex_t g_out_mu = PTHREAD_MUTEX_INITIALIZER;
static uint64_t g_max_bytes; static atomic_int g_full;
static int pack_put(uint64_t key, const uint8_t *d, size_t n) {
    static const uint8_t zero[16]; int ok = 1;
    pthread_mutex_lock(&g_out_mu);
    if (g_max_bytes && g_off + n > g_max_bytes) { atomic_store(&g_full, 1); pthread_mutex_unlock(&g_out_mu); return 0; }
    if (g_nidx == g_cap_idx) { g_cap_idx = g_cap_idx ? g_cap_idx * 2 : 1 << 16; g_idx = realloc(g_idx, sizeof *g_idx * g_cap_idx); }
    if (fwrite(d, 1, n, g_out) != n) ok = 0;
    size_t pad = (16 - (n & 15)) & 15; if (pad && fwrite(zero, 1, pad, g_out) != pad) ok = 0;
    if (ok) { g_idx[g_nidx++] = (pent){ key, g_off, (uint32_t)n, 0 }; g_off += n + pad; }
    pthread_mutex_unlock(&g_out_mu); return ok;
}

// ---------- figures ----------
static atomic_ullong st_tex, st_bc, st_levels, st_new, st_dup, st_in, st_out, st_skip_shape, st_skip_layout, st_skip_top, st_bad, st_packs;
static int g_astc = 1, g_top_skip, g_fast = 1;

static void one_texture(const uint8_t *bn, size_t len, const uint8_t *ti, uint8_t **scratch, size_t *scap) {
    atomic_fetch_add(&st_tex, 1);
    if ((size_t)(ti - bn) + 0xa0 > len) { atomic_fetch_add(&st_bad, 1); return; }
    uint32_t gfx = U32(ti, 0x1c); int nf = nvn_of_gfx(gfx); if (!nf) return;
    int bck = nvn_fmt_vk_decode(nf), etk = nvn_fmt_vk_transcode(nf); if (!bck || !etk) return;   // (decoded kinds are not kept by the engine's cache either)
    atomic_fetch_add(&st_bc, 1);
    uint8_t dim = ti[0x11]; uint16_t levels = U16(ti, 0x16); uint32_t w = U32(ti, 0x24), h = U32(ti, 0x28), dep = U32(ti, 0x2c), arr = U32(ti, 0x30), samples = U32(ti, 0x18);
    uint32_t size = U32(ti, 0x50); uint64_t ptab = U64(ti, 0x70);
    // the kinds the engine keys layer by layer as 2D images (nr_tex.c img_upload): 2D, 2D arrays (Scarlet / Violet: one of 29 BC7 layers at the title), cube maps
    //   (Sword / Shield: 27 BC4 ones) and cube map arrays; BRTI's surface type at 0x5c (1 2D, 3 cube, 5 2D array, 8 cube array)
    uint8_t type = ti[0x5c]; int target = 0; uint32_t nlay = 1, depth = 1;
    if (type == 1 && arr == 1) target = NVN_TARGET_2D;
    else if (type == 5 && arr >= 1) { target = 4; nlay = depth = arr; }
    else if (type == 3 && arr == 6) { target = 8; nlay = 6; }
    else if (type == 8 && arr >= 6 && arr % 6 == 0) { target = 9; nlay = arr; depth = arr / 6; }
    if (!target || dim != 2 || dep > 1 || samples > 1 || !levels || levels > 16 || !w || !h || w > 16384 || h > 16384 || nlay > 2048) { atomic_fetch_add(&st_skip_shape, 1); return; }
    if (ptab + 8ull * levels > len) { atomic_fetch_add(&st_bad, 1); return; }
    uint64_t m0 = U64(bn, ptab);
    nvn_texdesc d = { .target = target, .format = nf, .width = w, .height = h, .depth = depth, .levels = levels, .pkg_block_h = ti[0x34] + 1 };
    nvn_texlayout L; nvn_tex_layout(&d, &L);
    if (L.size > size || m0 + L.size > len) { atomic_fetch_add(&st_skip_layout, 1); return; }
    for (unsigned k = 0; k < levels; k++) if (U64(bn, ptab + 8 * k) != m0 + nvn_tex_level_offset(&d, k)) { atomic_fetch_add(&st_skip_layout, 1); return; }
    int bw, bh, bpb = nvn_fmt_bpb(nf, &bw, &bh); if (!bpb) return;
    int kind = (bck & 31) | 32 | g_astc << 6 | bc_transcode_fast_on() << 7, oblk = bc_transcode_blocks(bck); size_t ob = (size_t)bc_transcode_bytes(bck);
    for (unsigned l = 0; l < levels && !atomic_load(&g_full); l++) {
        uint32_t lw = w >> l ? w >> l : 1, lh = h >> l ? h >> l : 1;
        if (l == 0 && g_top_skip && (w >= (uint32_t)g_top_skip || h >= (uint32_t)g_top_skip) && levels > 1) { atomic_fetch_add(&st_skip_top, 1); continue; }
        uint32_t bx = (lw + bw - 1) / bw, by = (lh + bh - 1) / bh; size_t pitch = (size_t)bx * bpb, lsize = pitch * by;
        size_t opitch = (oblk ? bx : lw) * ob, osize = opitch * (oblk ? by : lh);
        if (*scap < lsize + osize) { free(*scratch); *scap = (lsize + osize) * 2; *scratch = malloc(*scap); if (!*scratch) { *scap = 0; return; } }
        uint8_t *lin = *scratch, *out = *scratch + lsize;
        for (uint32_t ly = 0; ly < nlay && !atomic_load(&g_full); ly++) {
            if (nvn_deswizzle(&d, l, ly, bn + m0, lin, pitch)) { atomic_fetch_add(&st_bad, 1); return; }
            atomic_fetch_add(&st_levels, 1);
            uint64_t key = tex_cache_key(lin, lsize, kind, (int)lw, (int)lh, 1);
            if (!set_add(key)) { atomic_fetch_add(&st_dup, 1); continue; }
            bc_transcode_image(bck, lin, pitch, (int)lw, (int)lh, out, opitch);
            if (pack_put(key, out, osize)) { atomic_fetch_add(&st_new, 1); atomic_fetch_add(&st_in, lsize); atomic_fetch_add(&st_out, osize); }
        }
    }
}
static void one_bntx(const uint8_t *bn, size_t len, uint8_t **scratch, size_t *scap);
// every BNTX in a file, wherever it sits (on a 4-byte boundary), each by its own size: a loose .bntx, an effect's VFXB .ptcl, a UI layout's SARC .arc, a Trinity file
static void scan_bntx(const uint8_t *d, size_t n, uint8_t **scratch, size_t *scap) {
    for (size_t i = 0; i + 0x40 <= n && !atomic_load(&g_full);) {
        const uint8_t *b = d + i; uint32_t fs;
        if (memcmp(b, "BNTX", 4) || U16(b, 0xc) != 0xfeff || (fs = U32(b, 0x1c)) < 0x40 || fs > n - i) { i += 4; continue; }
        one_bntx(b, fs, scratch, scap); i += (fs + 3) & ~(size_t)3;
    }
}
static void one_bntx(const uint8_t *bn, size_t len, uint8_t **scratch, size_t *scap) {
    if (len < 0x40 || memcmp(bn, "BNTX", 4)) return;
    for (size_t i = 0x20; i + 4 <= len; i += 8) if (!memcmp(bn + i, "BRTI", 4)) one_texture(bn, len, bn + i, scratch, scap);   // (BRTI blocks sit on 8-byte boundaries)
}
static void one_pack(const char *path) {
    int fd = open(path, O_RDONLY); if (fd < 0) return; struct stat st; if (fstat(fd, &st) || st.st_size < 0x28) { close(fd); return; }
    size_t n = (size_t)st.st_size; const uint8_t *d = mmap(NULL, n, PROT_READ, MAP_PRIVATE, fd, 0); close(fd); if (d == MAP_FAILED) return;
    uint8_t *scratch = NULL, *buf = NULL; size_t scap = 0, bcap = 0;
    if (!memcmp(d, "GFLXPACK", 8)) {
        int32_t nf = (int32_t)U32(d, 0x10); uint64_t ftab = U64(d, 0x18);
        for (int32_t k = 0; k < nf && ftab + 24ull * (k + 1) <= n && !atomic_load(&g_full); k++) {
            const uint8_t *e = d + ftab + 24ull * k; uint16_t typ = U16(e, 2); uint32_t usz = U32(e, 4), csz = U32(e, 8); uint64_t off = U64(e, 16);
            if (off + csz > n || usz < 0x40 || usz > (1u << 30)) continue;
            const uint8_t *data = NULL;
            if (typ == 0) data = d + off;
            else if (typ == 1 || typ == 2) {
                if (bcap < usz) { free(buf); bcap = usz; buf = malloc(bcap); if (!buf) { bcap = 0; continue; } }
                if (typ == 2) { if (lz4_block(d + off, csz, buf, usz)) { atomic_fetch_add(&st_bad, 1); continue; } }
                else { uLongf dl = usz; if (uncompress(buf, &dl, d + off, csz) != Z_OK || dl != usz) { atomic_fetch_add(&st_bad, 1); continue; } }
                data = buf;
            } else continue;
            if (!memcmp(data, "BNTX", 4)) one_bntx(data, usz, &scratch, &scap);
        }
    } else scan_bntx(d, n, &scratch, &scap);   // (a file holding BNTX uncompressed: a loose .bntx; an effect's VFXB .ptcl; a UI layout's SARC .arc)
    free(scratch); free(buf); munmap((void *)d, n);
}
static atomic_int g_next, g_live;
static void *worker(void *a) { (void)a; int i; while ((i = atomic_fetch_add(&g_next, 1)) < g_nfiles && !atomic_load(&g_full)) { one_pack(g_files[i]); atomic_fetch_add(&st_packs, 1); } atomic_fetch_sub(&g_live, 1); return NULL; }
// --stdin: BNTX files handed in on stdin (u64 length, the bytes; length 0 ends), by a feeder that reads packs this tool cannot (Scarlet / Violet's arc/data.trpfs,
//   Oodle-compressed: dm/android/tools/tex_prefill_trinity.py with the game's own decoder, dmoodle). A queue of 32 between the reader and the threads
static struct { uint8_t *p; size_t n; } g_q[32]; static int g_qh, g_qt, g_qend; static pthread_mutex_t g_qmu = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t g_qcv = PTHREAD_COND_INITIALIZER, g_qsp = PTHREAD_COND_INITIALIZER;
static atomic_ullong st_blobs;
static void *worker_stdin(void *a) {
    (void)a; uint8_t *scratch = NULL; size_t scap = 0;
    for (;;) {
        pthread_mutex_lock(&g_qmu); while (g_qh == g_qt && !g_qend) pthread_cond_wait(&g_qcv, &g_qmu);
        if (g_qh == g_qt) { pthread_mutex_unlock(&g_qmu); break; }
        uint8_t *p = g_q[g_qh % 32].p; size_t n = g_q[g_qh % 32].n; g_qh++; pthread_cond_signal(&g_qsp); pthread_mutex_unlock(&g_qmu);
        if (!atomic_load(&g_full)) scan_bntx(p, n, &scratch, &scap);   // (a Trinity file may hold its BNTX past a header of its own)
        free(p); atomic_fetch_add(&st_blobs, 1);
    }
    free(scratch); atomic_fetch_sub(&g_live, 1); return NULL;
}
static void read_stdin(void) {
    for (uint64_t n; fread(&n, 8, 1, stdin) == 1 && n && n < (1ull << 31);) {
        uint8_t *p = malloc(n); if (!p || fread(p, 1, n, stdin) != n) { free(p); break; }
        pthread_mutex_lock(&g_qmu); while (g_qt - g_qh >= 32) pthread_cond_wait(&g_qsp, &g_qmu);
        g_q[g_qt % 32].p = p; g_q[g_qt % 32].n = n; g_qt++; pthread_cond_signal(&g_qcv); pthread_mutex_unlock(&g_qmu);
    }
    pthread_mutex_lock(&g_qmu); g_qend = 1; pthread_cond_broadcast(&g_qcv); pthread_mutex_unlock(&g_qmu);
}
// --gpu-check: what the phone's Vulkan driver says, as the engine will see it (nr_core.c): 4 = it has BC textures (nothing to convert), 6 = the engine decodes them on this
//   GPU and would never open the pack (12-31: PowerVR and the Mali-G615 on r44 were given minutes of work and 6-10 GB for nothing), else ASTC LDR decides --astc.
//   -1: no answer (no Vulkan, no device): the caller decides. The phone's own driver is asked, never a driver package (gpu_id.custom 0)
void nr_test_gpu_ident(VkPhysicalDeviceProperties *p, int *driver_id, char *driver_info, size_t n) __attribute__((weak));   // (PC tests: another GPU's identity, as nr_quirk.c)
static int gpu_check(int *astc) {
    void *h = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL); if (!h) h = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL); if (!h) return -1;
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(h, "vkGetInstanceProcAddr"); if (!gipa) return -1;
    PFN_vkCreateInstance ci = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance"); if (!ci) return -1;
    VkApplicationInfo ai = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "tex_prefill", .apiVersion = VK_API_VERSION_1_0 };
    VkInstanceCreateInfo ii = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai }; VkInstance in;
    if (ci(&ii, NULL, &in) != VK_SUCCESS) return -1;
    PFN_vkEnumeratePhysicalDevices ep = (PFN_vkEnumeratePhysicalDevices)gipa(in, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceFeatures gf = (PFN_vkGetPhysicalDeviceFeatures)gipa(in, "vkGetPhysicalDeviceFeatures");
    PFN_vkGetPhysicalDeviceProperties gp = (PFN_vkGetPhysicalDeviceProperties)gipa(in, "vkGetPhysicalDeviceProperties");
    PFN_vkDestroyInstance di = (PFN_vkDestroyInstance)gipa(in, "vkDestroyInstance");
    uint32_t n = 1; VkPhysicalDevice pd; int r = -1;
    if (ep && gf && gp && ep(in, &n, &pd) >= 0 && n >= 1) {
        VkPhysicalDeviceFeatures f; gf(pd, &f); VkPhysicalDeviceProperties pr; gp(pd, &pr);
        if (nr_test_gpu_ident) { int did = -1; char info[VK_MAX_DRIVER_INFO_SIZE] = ""; nr_test_gpu_ident(&pr, &did, info, sizeof info); }
        const char *nb = getenv("DM_VK_NO_BC"); if ((nb && atoi(nb)) || getenv("DM_NR_NO_BC")) f.textureCompressionBC = VK_FALSE;   // (the engine's test switches: the path of GPUs without BC on any GPU, nr_core.c)
        *astc = f.textureCompressionASTC_LDR != 0; r = f.textureCompressionBC ? 4 : 0;
        printf("GPU %s: BC textures %s, ETC2 %s, ASTC %s\n", pr.deviceName, f.textureCompressionBC ? "yes" : "no", f.textureCompressionETC2 ? "yes" : "no", f.textureCompressionASTC_LDR ? "yes" : "no");
        gpu_id g = { .api = pr.apiVersion, .vendor = pr.vendorID, .driver_version = pr.driverVersion, .driver_id = -1 }; snprintf(g.name, sizeof g.name, "%s", pr.deviceName);
        if (!r && !f.textureCompressionETC2) r = 4;   // (no ETC2 either: the engine decodes, nothing it would read from here)
        else if (!r && gpu_bc_decoded(&g)) { r = 6; const char *e = getenv("DM_VK_BC_TRANSCODE");
            printf("the engine decodes BC textures on this GPU (%s): converted ones would not be read\n", e ? "DM_VK_BC_TRANSCODE=off" : "its rule for it, vk_quirks.h; DM_VK_BC_TRANSCODE=on converts"); }
    }
    if (di) di(in, NULL);
    return r;
}
static int cmp_pent(const void *a, const void *b) { uint64_t x = ((const pent *)a)->key, y = ((const pent *)b)->key; return (x > y) - (x < y); }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }

int main(int argc, char **argv) {
    const char *romfs = NULL, *out = NULL; int threads = 0, from_stdin = 0; long max_mb = 0;
    for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--stdin")) { from_stdin = 1; for (int k = i; k + 1 < argc; k++) argv[k] = argv[k + 1]; argc--; break; }
    for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--gpu-check-only")) { int a = 1, r = gpu_check(&a); return r < 0 ? 5 : r; }   // (tex_prefill_trinity.py asks before it starts)
    for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--gpu-check")) {   // (first: --astc after it still wins)
        for (int k = i; k + 1 < argc; k++) argv[k] = argv[k + 1]; argc--;
        int a = 1, r = gpu_check(&a); if (r == 4 || r == 6) { printf("DONE nothing to convert: %s\n", r == 4 ? "this GPU samples BC textures itself" : "the engine decodes them on this GPU"); return r; }
        if (r == 0) g_astc = a; break; }
    for (int i = 1; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--romfs")) romfs = argv[i + 1]; else if (!strcmp(argv[i], "--out")) out = argv[i + 1];
        else if (!strcmp(argv[i], "--astc")) g_astc = atoi(argv[i + 1]) != 0; else if (!strcmp(argv[i], "--threads")) threads = atoi(argv[i + 1]);
        else if (!strcmp(argv[i], "--top-skip")) g_top_skip = atoi(argv[i + 1]); else if (!strcmp(argv[i], "--fast")) g_fast = atoi(argv[i + 1]) != 0; else if (!strcmp(argv[i], "--max-mb")) max_mb = atol(argv[i + 1]);
        else { fprintf(stderr, "unknown option %s\n", argv[i]); return 2; }
    }
    if ((!romfs && !from_stdin) || !out) { fprintf(stderr, "tex_prefill (--romfs <dir> | --stdin) --out <file> [--astc 0|1] [--fast 0|1] [--threads N] [--top-skip N] [--max-mb N]\n"); return 2; }
    setenv("DM_VK_TRANSCODE_THREADS", "1", 1);   // (one thread an image: the textures themselves are spread over the threads)
    nvn_fmt_vk_bc(0); nvn_fmt_vk_etc(1, g_astc);   // (as the engine sets them on a GPU without BC, with ETC2 and (or not) ASTC)
    bc_transcode_fast(g_fast);   // (the engine's encoders: the fast ones by default, nr_tex.c DM_TEX_FAST)
    if (threads <= 0) { long c = sysconf(_SC_NPROCESSORS_ONLN); threads = c > 1 ? (int)c : 1; } if (threads > 64) threads = 64;
    g_max_bytes = max_mb > 0 ? (uint64_t)max_mb << 20 : 0;
    if (!from_stdin) { walk(romfs, 0); if (!g_nfiles) { printf("no texture packs under %s\n", romfs); return 3; } }
    char part[2100]; snprintf(part, sizeof part, "%s.part", out);
    g_out = fopen(part, "wb"); if (!g_out) { fprintf(stderr, "can't write %s\n", part); return 2; }
    static uint8_t head[64]; fwrite(head, 1, 64, g_out);
    double t0 = now(); pthread_t th[64];
    atomic_store(&g_live, threads); for (int i = 0; i < threads; i++) pthread_create(&th[i], NULL, from_stdin ? worker_stdin : worker, NULL);
    if (from_stdin) read_stdin();
    else for (int last = -1;;) { int done = (int)atomic_load(&st_packs); if (done * 100 / g_nfiles != last) { last = done * 100 / g_nfiles; printf("PROGRESS %d/%d\n", done, g_nfiles); fflush(stdout); }
        if (!atomic_load(&g_live)) break; usleep(200000); }
    for (int i = 0; i < threads; i++) pthread_join(th[i], NULL);
    qsort(g_idx, g_nidx, sizeof *g_idx, cmp_pent);
    uint64_t idx_off = g_off; int ok = fwrite(g_idx, sizeof *g_idx, g_nidx, g_out) == g_nidx;
    memcpy(head, "DMTP", 4); uint32_t v[4] = { 1, tex_cache_version(), (uint32_t)g_astc, 0 }; memcpy(head + 4, v, 16);
    uint64_t q[2] = { (uint64_t)g_nidx, idx_off }; memcpy(head + 24, q, 16);
    ok &= fseek(g_out, 0, SEEK_SET) == 0 && fwrite(head, 1, 64, g_out) == 64; ok &= fclose(g_out) == 0;
    if (!ok || rename(part, out)) { remove(part); fprintf(stderr, "can't write %s\n", out); return 2; }
    double t = now() - t0;
    printf("DONE textures %llu (BC %llu), levels %llu: %llu converted (%.1f MB -> %.1f MB), %llu duplicates; left out: %llu not plain 2D, %llu other layout, %llu top levels, %llu unreadable%s; %.1f s, %d threads\n",
           (unsigned long long)st_tex, (unsigned long long)st_bc, (unsigned long long)st_levels, (unsigned long long)st_new, st_in / 1048576.0, st_out / 1048576.0, (unsigned long long)st_dup,
           (unsigned long long)st_skip_shape, (unsigned long long)st_skip_layout, (unsigned long long)st_skip_top, (unsigned long long)st_bad, atomic_load(&g_full) ? ", stopped at --max-mb" : "", t, threads);
    return 0;
}
