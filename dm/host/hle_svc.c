// Horizon kernel system calls (triggered by the SDK runtime once the SDK is loaded). Only what the P1 boot chain needs is implemented: memory layout + heap + query + debug output + timing.
// Register convention: inputs w1.. / outputs w0=Result, x1=value (GetInfo / SetHeapSize), consistent with the public Horizon ABI.
#include "dm.h"
// The running game's program ID: DM_PROGRAM_ID=hex (the Android app sets it for the game chosen: one engine runs Pokémon Sword and Shield), else the profile's program_id
uint64_t dm_program_id(void) { static uint64_t pid; if (!pid) { const char *e = getenv("DM_PROGRAM_ID"); pid = e ? strtoull(e, NULL, 16) : DM_GAME_PROGRAM_ID; } return pid; }
#include <sys/mman.h>
#include <errno.h>
#include <unistd.h>
#include <unistd.h>
#include <sched.h>
#include <time.h>
#include <stdatomic.h>

// Reserve one whole block of guest address space, partitioned the Horizon way (address values are the real addresses returned by the host's mmap).
// It only takes address space, not memory.
// Size 5 GB: the game needs the first 1 GB (alias region, stacks) + one whole heap block (application memory pool of 3285 MiB, see APP_POOL below),
// about 4.2 GB in total; on iOS without the "extended virtual addressing" entitlement a single reservation can be at most 6 GB
// (read on a real device: 6 GB succeeds, 7 GB fails), so it cannot be made any wider --
// with an 8 GB reservation, builds from developer accounts that cannot sign that entitlement (free accounts) would exit at this step.
static size_t g_reserve;          // DM_GAME_MEM_RESERVE, plus what DM_APP_POOL_MB adds over the profile's pool (mem_init)
#define RESERVE g_reserve   // SMBW: the heap needs only 1.47 GB, so the block stays at 5 GB (the total proven on a real device; a single 6 GB block can be reserved, but Metal etc. still need address space)
static uint8_t *g_as;              // ASLR region base = the whole block
static uint8_t *g_heap; static size_t g_heap_cur, g_heap_cap;
// The address range lies entirely within the currently opened (readable and writable) part of the guest heap: such reads need no kernel trap to check, memcpy directly (used where guest memory is read every tick, such as diag.c tk_rd)
int dm_guest_heap_readable(uint64_t a, size_t n) { uint64_t b = (uint64_t)(uintptr_t)g_heap; size_t cur = g_heap_cur; return g_heap && a >= b && n <= cur && a - b <= cur - n; }
static uint8_t *g_alias; static size_t g_alias_cap;
static _Atomic uint64_t *g_alias_bits;   // alias region page bitmap (alias_pages)
static uint8_t *g_stack; static size_t g_stack_cap;
// The address lies in the guest address block (every guest thread stack is here: the game's own heap or the stack region); the big-stack entry (hle_bigstack.c) uses it to decide whether to switch stacks
// DM_SCAN_F32=<value>[,<value> ...] (a test, never on by default): every 10 s the game's readable memory (its heap and modules, from /proc/self/maps) is searched for
//   those exact 32-bit floats, and where they are is logged (module+offset or heap+offset), with the places from the round before that no longer hold them and what
//   they hold now. Finds the live copy of a value the game copied from its data at start (Legends: Arceus' 1/30 frame step, for a 60 fps patch at the right speed)
#include <pthread.h>
enum { SCAN_KEEP = 48 };
static void *scan_f32_main(void *a) {
    (void)a; float v[4]; int nv = 0; char buf[128]; snprintf(buf, sizeof buf, "%s", getenv("DM_SCAN_F32"));
    for (char *t = strtok(buf, ","); t && nv < 4; t = strtok(NULL, ",")) v[nv++] = strtof(t, NULL);
    static uintptr_t prev[4][SCAN_KEEP]; static int nprev[4];
    for (int round = 1;; round++) {
        sleep(10);
        uintptr_t lo0 = (uintptr_t)g_as, hi0 = lo0 + RESERVE;
        for (int k = 0; k < nv; k++) {
            uint32_t bits; memcpy(&bits, &v[k], 4);
            // the places from the round before: still the value, or what they hold now
            for (int i = 0; i < nprev[k]; i++) { uint32_t now; memcpy(&now, (void *)prev[k][i], 4);
                if (now != bits) { float f; memcpy(&f, &now, 4); module_t *m = module_of((void *)prev[k][i]);
                    if (m) LOG("[scan] %g at %s+%#llx is now %g", v[k], m->name, (unsigned long long)(prev[k][i] - (uintptr_t)m->base), f);
                    else LOG("[scan] %g at heap+%#llx is now %g", v[k], (unsigned long long)(prev[k][i] - (uintptr_t)g_heap), f); } }
            FILE *mf = fopen("/proc/self/maps", "r"); if (!mf) break;
            char ln[512]; long hits = 0; nprev[k] = 0; char line[1024]; int o = 0;
            while (fgets(ln, sizeof ln, mf)) {
                unsigned long lo, hi; char perm[8];
                if (sscanf(ln, "%lx-%lx %7s", &lo, &hi, perm) != 3 || perm[0] != 'r') continue;
                int inmod = 0; for (int q = 0; q < g_nmod; q++) { uintptr_t mb = (uintptr_t)g_mod[q].base, me = mb + g_mod[q].size; if (lo < me && hi > mb) { inmod = 1; if (lo < mb) lo = mb; if (hi > me) hi = me; break; } }
                if (!inmod) { if (hi <= lo0 || lo >= hi0) continue; if (lo < lo0) lo = lo0; if (hi > hi0) hi = hi0; }
                if (lo >= (uintptr_t)g_heap && lo < (uintptr_t)g_heap + g_heap_cap && hi > (uintptr_t)g_heap + g_heap_cur) hi = (uintptr_t)g_heap + g_heap_cur;   // (the heap's tail may be given back)
                for (const uint32_t *w = (const uint32_t *)lo; (uintptr_t)(w + 1) <= hi; w++) if (*w == bits) {
                    hits++; if (nprev[k] < SCAN_KEEP) prev[k][nprev[k]++] = (uintptr_t)w;
                    if (hits <= 64 && round == 2) {   // (round 2: every place once, with the mapping it is in)
                        const char *nm = strchr(ln, '/'); char rg[96] = ""; if (nm) snprintf(rg, sizeof rg, "%.*s", (int)strcspn(nm, "\n"), nm);
                        module_t *m2 = module_of(w);
                        LOG("[scan] %g at %p (%s+%#llx) in %lx-%lx %s %s", v[k], (void *)w, m2 ? m2->name : "as", (unsigned long long)((uintptr_t)w - (m2 ? (uintptr_t)m2->base : lo0)), lo, hi, perm, rg); }
                    if (hits <= 12) { module_t *m = module_of(w);
                        o += m ? snprintf(line + o, sizeof line - o, " %s+%#llx", m->name, (unsigned long long)((uintptr_t)w - (uintptr_t)m->base))
                               : snprintf(line + o, sizeof line - o, " heap+%#llx", (unsigned long long)((uintptr_t)w - (uintptr_t)g_heap)); if (o >= (int)sizeof line) o = (int)sizeof line - 1; } }
            }
            fclose(mf);
            LOG("[scan] round %d, %g: %ld places%s", round, v[k], hits, line);
        }
    }
    return NULL;
}
// The places in the guest's own memory (its heap and the rest of its address block, not the modules) of an 8-byte aligned u64 followed by the byte tag: how many there are,
//   the first max of them in out (hle_oodle.c: the Lua constants it marked)
int dm_guest_scan_u64(uint64_t bits, int tag, uintptr_t *out, int max) {
    uintptr_t lo0 = (uintptr_t)g_as, hi0 = lo0 + RESERVE; int n = 0;
    FILE *mf = fopen("/proc/self/maps", "r"); if (!mf) return -1;
    char ln[512];
    while (fgets(ln, sizeof ln, mf)) {
        unsigned long lo, hi; char perm[8];
        if (sscanf(ln, "%lx-%lx %7s", &lo, &hi, perm) != 3 || perm[0] != 'r' || perm[1] != 'w' || hi <= lo0 || lo >= hi0) continue;
        if (lo < lo0) lo = lo0; if (hi > hi0) hi = hi0;
        if (lo >= (uintptr_t)g_heap && lo < (uintptr_t)g_heap + g_heap_cap && hi > (uintptr_t)g_heap + g_heap_cur) hi = (uintptr_t)g_heap + g_heap_cur;   // (the heap's tail may be given back)
        int skip = 0; for (int q = 0; q < g_nmod; q++) { uintptr_t mb = (uintptr_t)g_mod[q].base, me = mb + g_mod[q].size; if (lo < me && hi > mb) skip = 1; }
        if (skip) continue;
        for (const uint64_t *w = (const uint64_t *)((lo + 7) & ~(uintptr_t)7); (uintptr_t)(w + 2) <= hi; w++)
            if (*w == bits && ((const uint8_t *)w)[8] == (uint8_t)tag) { if (n < max) out[n] = (uintptr_t)w; n++; }
    }
    fclose(mf); return n;
}
// DM_POKE_F32=<module>:<offset>=<value>[,...] (a test, never on by default): those floats written once at start, before the game reads them (with DM_SCAN_F32 the
//   scan then shows where the new value flows, e.g. Legends: Arceus' frame step set to 1/60 for a 60 fps test)
static void poke_f32(void) {
    const char *e = getenv("DM_POKE_F32"); if (!e) return;
    char buf[256]; snprintf(buf, sizeof buf, "%s", e);
    for (char *t = strtok(buf, ","); t; t = strtok(NULL, ",")) {
        char *c = strchr(t, ':'), *q = c ? strchr(c, '=') : NULL; if (!c || !q) continue; *c = 0; *q = 0;
        unsigned long long off = strtoull(c + 1, NULL, 0); float v = strtof(q + 1, NULL);
        for (int i = 0; i < g_nmod; i++) if (!strcmp(g_mod[i].name, t) && off + 4 <= g_mod[i].size) {
            float was; memcpy(&was, g_mod[i].base + off, 4); memcpy(g_mod[i].base + off, &v, 4);
            LOG("[poke] %s+%#llx: %g -> %g", t, off, was, v); }
    }
}
static void scan_f32_start(void) {
    static int poked; if (!poked++) poke_f32();
    static int started; if (started || !getenv("DM_SCAN_F32")) return; started = 1;
    pthread_t t; if (!pthread_create(&t, NULL, scan_f32_main, NULL)) { pthread_detach(t); LOG("[scan] DM_SCAN_F32=%s: the game's memory searched every 10 s", getenv("DM_SCAN_F32")); }
}
// the guest's memory for the cheat engine (cheats.c): the whole block, the heap as opened so far, the alias region
void dm_guest_regions(uint64_t *as, uint64_t *as_n, uint64_t *heap, uint64_t *heap_n, uint64_t *alias, uint64_t *alias_n) {
    *as = (uint64_t)(uintptr_t)g_as; *as_n = g_as ? RESERVE : 0; *heap = (uint64_t)(uintptr_t)g_heap; *heap_n = g_heap_cur; *alias = (uint64_t)(uintptr_t)g_alias; *alias_n = g_alias_cap;
}
int dm_guest_as_contains(uintptr_t a) { uintptr_t b = (uintptr_t)g_as; return g_as && a >= b && a - b < RESERVE; }

// DM_APP_POOL_MB: a larger pool than the Switch's (profile app_pool), e.g. for Legends: Z-A with the Switch 2 Edition's textures (dm/tools/za_hires.py: four times the
//   texels in the shared textures it loads at start; 3.21 GB ran out at 1.05 GB mapped). Kept within the alias region, where games of SDKs that map physical memory put it
static uint64_t app_pool(void) {
    static uint64_t v; if (v) return v;
    v = DM_GAME_APP_POOL; const char *e = getenv("DM_APP_POOL_MB");
    if (e && atoll(e) > 0) { uint64_t want = (uint64_t)atoll(e) << 20; if (want > v) { v = want; LOG("[mem] application pool %.2f GB (DM_APP_POOL_MB; the profile's is %.2f GB)", v / 1073741824.0, DM_GAME_APP_POOL / 1073741824.0); } }
    return v;
}
#define APP_POOL app_pool()
static void *alias_windows_thread(void *arg);
static void mem_init(void) {
    if (g_as) return;
    // DM_APP_POOL_MB above the profile's pool: the alias region (where games of SDKs that map physical memory put their pool) and the block grow by as much
    size_t extra = APP_POOL > DM_GAME_APP_POOL ? (size_t)((APP_POOL - DM_GAME_APP_POOL + 0xfffffff) & ~(uint64_t)0xfffffff) : 0;
    g_reserve = DM_GAME_MEM_RESERVE + extra;
#if !DM_PORT_LUMIOSE   // (Scarlet / Violet's 4 GB StandardAllocator block; Z-A's 5 GB layout boots as it is, mmap where it lands)
    // Placed so the alias region's first address past the SDK's node area (0x3e00000 after dm/tools/patch_nso.py's cut) lies just before a 1 GB boundary: the region allocator
    //   aligns a block of 1 GB or more to 1 GB, and Scarlet / Violet's 4 GB StandardAllocator block must fit in the 4.875 GB alias region. Wherever mmap happened to
    //   put the block, up to 1 GB went to that alignment; past 0.81 GB the block no longer fitted and nninitStartup aborted (Break at sdk+0x3cd970 from
    //   main+0x167d558, exit 42): about one start in five, "crashes at launch a few times before working" (12-12). A gap of exactly 0 failed too (every start on
    //   the S25+: the block is not placed against the node area); 77 logged starts worked at gaps of 0.028 .. 0.782 GB, most at 0.24 .. 0.28 and 0.6 .. 0.75.
    //   So the 1 GB boundary is put 0.25 GB past the node area. Reserved with 1 GB of slack, the rest given back
    //   (where the slack cannot be had, as on iOS past 6 GB: placed where mmap puts it, as before)
    {   const size_t gb = (size_t)1 << 30, node = 0x3e00000; uint8_t *r = mmap(NULL, RESERVE + gb, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
        if (r != MAP_FAILED) {
            const size_t gap = 0x10000000;   // (0.25 GB between the node area and the 1 GB boundary)
            uintptr_t want = ((uintptr_t)r + 0x10000000 + node + gap + gb - 1) & ~(uintptr_t)(gb - 1);
            g_as = (uint8_t *)(want - gap - node - 0x10000000);
            if (g_as > r) munmap(r, (size_t)(g_as - r));
            if (r + RESERVE + gb > g_as + RESERVE) munmap(g_as + RESERVE, (size_t)(r + RESERVE + gb - (g_as + RESERVE)));
        } else g_as = mmap(NULL, RESERVE, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    }
#else
    g_as = mmap(NULL, RESERVE, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
#endif
    if (g_as == MAP_FAILED) die("reserve guest AS");
    // Fixed partition (all inside the reserved block): alias 2.875 GB, stack 256 MB, heap the remaining 1.625 GB.
    // In newer SDKs the AddressRegionManager always takes 0x3fe00000 (~1 GB) at the start of the alias region as its node area (sdk 0x134728) before handing out regions; with a 512 MB alias region the very first AllocateAddressRegion fails (0x1803).
    // SMBW also defines a 1792000 KB (1.75 GB) VirtualAddressMemory in HeapDef (System/HeapSize): it is subtracted from the memory pool before the heap is opened (SetHeapSize asks for only 0x5be00000),
    //   and resource loading then MapPhysicalMemory's into the alias region after the node area on demand. With a 1.25 GB alias region only about 256 MB was left there, and 3 MB-class layout archives (WipeCourseIn / WipeWarp)
    //   got no address, were skipped, and crashed on a null pointer when used (main +0x373e04). So alias = node area + 1.75 GB + slack; the heap needs only 1.47 GB, and 2.625 GB is plenty.
    // The alias and stack sizes come from the game profile (mem_alias / mem_stack), the heap takes the rest; Mario: alias 0xB8000000, stack 0x10000000 → stack at +0xC8000000, heap at +0xD8000000
    g_alias = g_as + 0x10000000; g_alias_cap = DM_GAME_MEM_ALIAS + extra;
    g_stack = g_alias + g_alias_cap; g_stack_cap = DM_GAME_MEM_STACK;
    g_heap  = g_stack + g_stack_cap; g_heap_cap  = RESERVE - (size_t)(g_heap - g_as);
    if (!(g_alias_bits = calloc((g_alias_cap >> 18) + 1, sizeof *g_alias_bits))) die("alias region page bitmap calloc");
    LOG("guest AS %p +%#llx  heap %p alias %p stack %p", g_as, (unsigned long long)RESERVE, g_heap, g_alias, g_stack);
    const char *aw = getenv("DM_ALIAS_WINDOWS");
    if (aw && atoi(aw) > 0) { pthread_t th; if (!pthread_create(&th, NULL, alias_windows_thread, (void *)(uintptr_t)atoi(aw))) pthread_detach(th); }
}

// Application memory pool = the 3285 MB the Switch (4 GB model) gives applications. At startup (main+0x1b66160) the game sets the whole total reported by QueryMemoryInfo as the heap, retrying with 2 MB less on failure,
// and hands the whole block to its own StandardAllocator (main+0x32137a0) -- so heap size = pool − image footprint, it has only as much as the host reports.
// Previously 3 GB was reported here and SetHeapSize never failed: the heap was about 150 MB smaller than on the real device, at the run entry peak the main heap had only about 18 MB left, and under high local load a timing shift made a 128 KB request return null,
// which the guest writes to without a null check (CRASH main+0x1b36138, re-verified after merge with inv_tap).
static size_t image_bytes(void) { size_t n = 0; for (int i = 0; i < g_nmod; i++) n += g_mod[i].size; return (n + 0x1fffff) & ~(size_t)0x1fffff; }
// Giant bss (modules with the patch area before the base, patch_nso.py FAR): the image bytes beyond the file part. Used memory was reported as "heap + 64 MB", where the 64 MB covers ordinary modules' code and data (Mario's two modules are about 74 MB together,
// and the heap it opens = pool − 64 MB − 1.75 GB virtual address memory − 1 MB = 0x5be00000, as on hardware); Metroid Dread's main has about 1.8 GB of bss, the engine's static heap, which the Switch counts as used;
// without it the game asks for pool − 64 MB = 3.15 GB of heap
static size_t big_bss_bytes(void) { size_t n = 0; for (int i = 0; i < g_nmod; i++) if (g_mod[i].patch_off < 0) n += g_mod[i].size - g_mod[i].file_image_len; return n; }

// For memory accounting (memstat.m): the range of the whole guest address space block (base = NULL when not initialized)
void svc_guest_range(uint8_t **base, size_t *size) { *base = g_as; *size = RESERVE; }

enum { I_CoreMask=0, I_PriorityMask=1, I_AliasAddr=2, I_AliasSize=3, I_HeapAddr=4, I_HeapSize=5,
       I_TotalMem=6, I_UsedMem=7, I_DebuggerAttached=8, I_ResourceLimit=9, I_IdleTick=10, I_RandomEntropy=11,
       I_AslrAddr=12, I_AslrSize=13, I_StackAddr=14, I_StackSize=15, I_SysResTotal=16, I_SysResUsed=17,
       I_ProgramId=18, I_InitProcIdRange=19, I_UserExcAddr=20, I_TotalNonSys=21, I_UsedNonSys=22, I_IsApplication=23 };

static uint8_t g_seen[256];

// Registry of mapped ranges (MapMemory stacks, MapPhysicalMemory alias pages), QueryMemory reports from it; the SDK relies on it to find free space.
// g_map_lock is held over a whole lookup + check + change (and over QueryMemory's reads): map_find's index is only valid under it, since map_del moves the last entry into the freed slot.
// The lock used to cover only the add and the delete, so two threads unmapping at once (stacks of exiting threads) could delete through a stale index and drop another live mapping
#define MAX_MAP 4096
static struct { uint64_t base, size, src; uint32_t state; } g_map[MAX_MAP];
static int g_nmap;
static pthread_mutex_t g_map_lock = PTHREAD_MUTEX_INITIALIZER;
static int map_find(uint64_t a, uint64_t n) {       // returns a 1-based index, 0 = no overlap; caller holds g_map_lock
    for (int i = 0; i < g_nmap; i++) if (a < g_map[i].base + g_map[i].size && g_map[i].base < a + n) return i + 1;
    return 0;
}
static void map_add(uint64_t b, uint64_t n, uint64_t src, uint32_t st) {   // caller holds g_map_lock
    if (g_nmap >= MAX_MAP) die("mapping table full");
    g_map[g_nmap++] = (typeof(g_map[0])){b, n, src, st};
}
static void map_del(int i) { g_map[i] = g_map[--g_nmap]; }   // caller holds g_map_lock

// ---- Mod code plugins (exlaunch's subsdk, Compass for Scarlet / Violet: loader.c g_dm_plugins) ----
// exlaunch writes its hooks through a second, writable view of the code: svcMapProcessMemory(rw, own process, code, size) (exlaunch rw_pages.cpp). Horizon maps the same
//   physical pages twice; here the code pages are moved into a memfd the first time a range is asked for (copied, then mapped back over themselves MAP_SHARED with the
//   protection they had), and the view is the same memfd mapped read-write at the address exlaunch chose (virtmemFindAslr: a free spot of the guest address space).
//   ART's JIT keeps its code the same way (a memfd mapped executable and writable), so Android lets an app do it. Only a plugin asks: games never call 0x74 / 0x75
extern int g_dm_plugins; extern uint8_t *g_fake_rtld;   // (loader.c: plugins loaded; the stand-in rtld before main)
#if defined(__linux__)
#include <sys/syscall.h>
#ifndef MFD_CLOEXEC
#define MFD_CLOEXEC 1u
#endif
static struct { uint64_t lo, hi; int fd; } g_shr[64]; static int g_nshr;
static int shr_at(uint64_t a) { for (int i = 0; i < g_nshr; i++) if (a >= g_shr[i].lo && a < g_shr[i].hi) return i; return -1; }
// the protection of the host mapping holding a, and where that mapping ends (/proc/self/maps); -1 when nothing is mapped there
static int host_prot(uint64_t a, uint64_t *end) {
    FILE *f = fopen("/proc/self/maps", "r"); char ln[512]; int prot = -1;
    while (f && fgets(ln, sizeof ln, f)) { unsigned long s, e; char pr[8] = "";
        if (sscanf(ln, "%lx-%lx %7s", &s, &e, pr) != 3 || a < s || a >= e) continue;
        prot = (pr[0] == 'r' ? PROT_READ : 0) | (pr[1] == 'w' ? PROT_WRITE : 0) | (pr[2] == 'x' ? PROT_EXEC : 0); *end = e; break; }
    if (f) fclose(f);
    return prot;
}
// [lo, hi) (host pages) backed by memfds from here on: the parts not yet shared are copied into a new memfd and mapped back in place; 0 = done
static int share_range(uint64_t lo, uint64_t hi) {
    for (uint64_t a = lo; a < hi; ) {
        int k = shr_at(a); if (k >= 0) { a = g_shr[k].hi; continue; }
        uint64_t e = hi; for (int i = 0; i < g_nshr; i++) if (g_shr[i].lo > a && g_shr[i].lo < e) e = g_shr[i].lo;
        if (g_nshr >= (int)(sizeof g_shr / sizeof *g_shr)) { LOG("[RED] plugins: too many shared code ranges"); return -1; }
        int fd = (int)syscall(__NR_memfd_create, "dm-plugin-code", MFD_CLOEXEC);
        if (fd < 0 || ftruncate(fd, (off_t)(e - a)) || pwrite(fd, (void *)a, e - a, 0) != (ssize_t)(e - a)) {
            LOG("[RED] plugins: the code at %#llx+%#llx could not be copied into shared memory (%s)", (unsigned long long)a, (unsigned long long)(e - a), strerror(errno)); if (fd >= 0) close(fd); return -1; }
        // that this phone lets such memory run (as for ART's JIT) before anything is replaced: the game stays as it was otherwise
        void *t = mmap(NULL, e - a, PROT_READ | PROT_EXEC, MAP_SHARED, fd, 0);
        if (t == MAP_FAILED) { LOG("[RED] plugins: shared code memory cannot be made executable on this phone (%s): the plugin cannot hook the game", strerror(errno)); close(fd); return -1; }
        munmap(t, e - a);
        for (uint64_t p = a; p < e; ) {
            uint64_t pe = e; int prot = host_prot(p, &pe); if (pe > e) pe = e;
            if (prot < 0) { LOG("[RED] plugins: %#llx is not mapped", (unsigned long long)p); close(fd); return -1; }
            if (mmap((void *)p, pe - p, prot, MAP_SHARED | MAP_FIXED, fd, (off_t)(p - a)) == MAP_FAILED) die("plugins: the code at %#llx could not be mapped back (%s)", (unsigned long long)p, strerror(errno));
            p = pe;
        }
        __builtin___clear_cache((char *)a, (char *)e);
        g_shr[g_nshr].lo = a; g_shr[g_nshr].hi = e; g_shr[g_nshr].fd = fd; g_nshr++;
        LOG("plugins: code %#llx+%#llx now in shared memory (a writable view can be made)", (unsigned long long)a, (unsigned long long)(e - a));
        a = e;
    }
    return 0;
}
// svc 0x74 MapProcessMemory(dst, process, src, size) / 0x75 UnmapProcessMemory(dst, process, src, size): only this process (exlaunch passes the handle GetInfo 65001 gave)
static uint64_t procmem_svc(int num, uint64_t *regs) {
    uint64_t dst = regs[0], src = regs[2], size = regs[3], pg = (uint64_t)getpagesize();
    if (!g_dm_plugins) { LOG("[RED] svc %#x %sProcessMemory without a mod plugin: refused", num, num == 0x74 ? "Map" : "Unmap"); regs[0] = 0xE401; return 0; }
    if ((dst | src | size) & (pg - 1) || !size) {
        LOG("[RED] plugins: %sProcessMemory %#llx <- %#llx +%#llx is not on %llu KB pages (this phone's page size): refused", num == 0x74 ? "Map" : "Unmap",
            (unsigned long long)dst, (unsigned long long)src, (unsigned long long)size, (unsigned long long)(pg >> 10));
        regs[0] = 0xCC01; return 0; }
    int in_as = dm_guest_as_contains((uintptr_t)dst) && dm_guest_as_contains((uintptr_t)(dst + size - 1));
    pthread_mutex_lock(&g_map_lock);
    if (num == 0x75) {
        int k = map_find(dst, size);
        if (!k || g_map[k - 1].base != dst || g_map[k - 1].size != size || g_map[k - 1].state != 0x0F) { pthread_mutex_unlock(&g_map_lock); regs[0] = 0xD401; return 0; }
        if (in_as) mmap((void *)dst, size, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_FIXED | MAP_NORESERVE, -1, 0); else munmap((void *)dst, size);   // (the guest address space stays reserved)
        map_del(k - 1); pthread_mutex_unlock(&g_map_lock);
        regs[0] = 0; return 0;
    }
    if ((uint8_t *)dst < g_heap + g_heap_cap && (uint8_t *)dst + size > g_heap) { pthread_mutex_unlock(&g_map_lock); regs[0] = 0xDC01; return 0; }   // (not over the heap region)
    if (map_find(dst, size) || share_range(src, src + size)) { pthread_mutex_unlock(&g_map_lock); regs[0] = 0xDC01; return 0; }
    for (uint64_t a = src; a < src + size; ) {
        int k = shr_at(a); uint64_t e = g_shr[k].hi < src + size ? g_shr[k].hi : src + size;
        void *want = (void *)(dst + (a - src));
        void *p = mmap(want, e - a, PROT_READ | PROT_WRITE, MAP_SHARED | (in_as ? MAP_FIXED : MAP_FIXED_NOREPLACE), g_shr[k].fd, (off_t)(a - g_shr[k].lo));
        if (p != want) { LOG("[RED] plugins: the writable view at %p could not be mapped (%s)", want, strerror(errno)); if (p != MAP_FAILED) munmap(p, e - a);
            pthread_mutex_unlock(&g_map_lock); regs[0] = 0xDC01; return 0; }
        a = e;
    }
    map_add(dst, size, src, 0x0F /*ProcessMemory*/);
    pthread_mutex_unlock(&g_map_lock);
    { static _Atomic int n; if (atomic_fetch_add(&n, 1) < 16) LOG("plugins: writable view %#llx of the code at %#llx+%#llx (%s)", (unsigned long long)dst, (unsigned long long)src, (unsigned long long)size, module_of((void *)src) ? module_of((void *)src)->name : "?"); }
    regs[0] = 0; return 0;
}
// QueryMemory outside the guest's regions with plugins loaded: exlaunch walks the whole address space from 0 to find the modules (mem_layout.cpp FindModules), so host
//   memory is answered as one free block up to the next region the guest knows (the guest address space, the modules and their patch areas, the stand-in rtld, this
//   thread's stack), not 4 KB at a time; the last block ends at the top of the address space, where the walk wraps and stops
static void qm_host_free(uint64_t addr, uint64_t *base, uint64_t *size) {
    uint64_t lo = 0, hi = 0;   // hi 0 = the top
    #define QM_EDGE(s, e) do { uint64_t s_ = (s), e_ = (e); if (e_ <= addr && e_ > lo) lo = e_; if (s_ > addr && (!hi || s_ < hi)) hi = s_; } while (0)
    QM_EDGE((uint64_t)g_as, (uint64_t)g_as + RESERVE);
    if (g_fake_rtld) QM_EDGE((uint64_t)g_fake_rtld, (uint64_t)g_fake_rtld + 0xC000);
    for (int i = 0; i < g_nmod; i++) { uint64_t b = (uint64_t)g_mod[i].base; QM_EDGE(b, b + g_mod[i].size);
        if (g_mod[i].patch_off < 0) QM_EDGE(b + g_mod[i].patch_off, b + g_mod[i].patch_off + g_mod[i].patch_len); }
    { uint64_t top = (uint64_t)pthread_get_stackaddr_np(pthread_self()), ssz = pthread_get_stacksize_np(pthread_self()); QM_EDGE(top - ssz, top); }
    #undef QM_EDGE
    *base = lo; *size = hi - lo;   // (hi 0: up to 2^64, the size wraps as Horizon's last block does)
}
#else
static uint64_t procmem_svc(int num, uint64_t *regs) { (void)num; regs[0] = 0xE401; return 0; }
static void qm_host_free(uint64_t addr, uint64_t *base, uint64_t *size) { *base = addr & ~0xFFFull; *size = 0x1000; }
#endif


// One bit per 4 KB page of the alias region (mapped = 1): Map sets bits, Unmap clears them; returns the number of pages whose state really changed (signed: positive for Map, negative for Unmap)
static int64_t alias_pages(uint64_t off, uint64_t n, int map) {
    int64_t ch = 0;
    for (uint64_t p = off >> 12, e = (off + n + 0xFFF) >> 12; p < e; ) {
        uint64_t sh = p & 63, k = 64 - sh < e - p ? 64 - sh : e - p, m = (k == 64 ? ~0ull : (1ull << k) - 1) << sh;
        uint64_t old = map ? atomic_fetch_or(&g_alias_bits[p >> 6], m) : atomic_fetch_and(&g_alias_bits[p >> 6], ~m);
        ch += __builtin_popcountll((map ? ~old : old) & m);
        p += k;
    }
    return map ? ch : -ch;
}
// Pages of the range not mapped yet (the bitmap is left alone)
static int64_t alias_unmapped(uint64_t off, uint64_t n) {
    int64_t c = 0;
    for (uint64_t p = off >> 12, e = (off + n + 0xFFF) >> 12; p < e; ) {
        uint64_t sh = p & 63, k = 64 - sh < e - p ? 64 - sh : e - p, m = (k == 64 ? ~0ull : (1ull << k) - 1) << sh;
        c += __builtin_popcountll(~atomic_load(&g_alias_bits[p >> 6]) & m);
        p += k;
    }
    return c;
}
static _Atomic int64_t g_alias_mapped;   // bytes mapped in the alias region (page bitmap)
static pthread_mutex_t g_phys_mu = PTHREAD_MUTEX_INITIALIZER;   // mem_map_limit: the pool check and the map it allows are one step

// Diagnostic DM_ALIAS_WINDOWS=<window MB>: every 30 s, the mapped memory of each window of that size in the alias region (windows aligned to the size in absolute addresses, counted from the page
// bitmap; windows with nothing mapped are left out). For sizing an allocator that reserves fixed, aligned windows and commits pages from each window's start: Unreal's FMallocBinned3 takes
// 74 pools of 512 MB (Octopath Traveler 0, main+0x9f748)
static void *alias_windows_thread(void *arg) {
    uint64_t win = (uint64_t)(uintptr_t)arg << 20, a0 = (uint64_t)(uintptr_t)g_alias, a1 = a0 + g_alias_cap;
    for (;;) {
        sleep(30);
        char line[8192]; size_t o = 0; uint64_t tot = 0;
        for (uint64_t w = a0 & ~(win - 1); w < a1 && o < sizeof line - 64; w += win) {
            uint64_t n = 0, p0 = (w > a0 ? w - a0 : 0) >> 12, p1 = ((w + win < a1 ? w + win : a1) - a0) >> 12;
            for (uint64_t p = p0; p < p1; p++) n += atomic_load(&g_alias_bits[p >> 6]) >> (p & 63) & 1;
            if (n) { o += snprintf(line + o, sizeof line - o, " +%#llx:%.1f", (unsigned long long)(w - (a0 & ~(win - 1))), n * 4096 / 1048576.0); tot += n; }
        }
        LOG("[mem] alias windows of %llu MB (window offset:MB mapped), %.1f MB in all:%s", (unsigned long long)(win >> 20), tot * 4096 / 1048576.0, line);
    }
    return NULL;
}

// What freed memory (a heap that shrinks, UnmapPhysicalMemory) does with its pages. MADV_FREE leaves them resident, counted in the process's RSS, which Android's low-memory
// killer looks at, until the kernel runs short; on Android MADV_DONTNEED returns them at once (they come back zeroed, as Horizon's do). DM_UNMAP_FREE=1 keeps MADV_FREE there
static int unmap_advice(void) {
#ifdef __ANDROID__
    static int mode = -1; if (mode < 0) { const char *e = getenv("DM_UNMAP_FREE"); mode = e && atoi(e) ? MADV_FREE : MADV_DONTNEED; }
    return mode;
#else
    return MADV_FREE;
#endif
}

int svc_thread(int num, uint64_t *regs);   // hle_thread.c: thread and synchronization kind

uint64_t svc_dispatch(int num, uint64_t *regs, uint64_t orig_addr) {
    { void hlecount_svc(int); hlecount_svc(num); }   // DM_HLECOUNT: svc counts by number
    mem_init();
    if (svc_thread(num, regs)) return regs[0];
    switch (num) {
    case 0x01: {  // SetHeapSize(out_addr*, size)  → x1 = heap base
        size_t size = regs[1];
        if (size > g_heap_cap) { LOG("SetHeapSize OOM: req %#zx > cap %#zx", size, g_heap_cap); regs[0] = 0xD401; return 0; }
        if (size + image_bytes() > APP_POOL) {   // exceeds the application memory pool: ResultLimitReached. At startup the game retries in 2 MB decrements until it fits (main+0x1b66184)
            // Logged once (Mario's retries would repeat it): a game that sizes its heap as pool − used memory and does not retry stops here when its modules are larger than the used memory reported
            // (profile mem_used; the NSP script's probe boot reads this line, and sets mem_used when no SetHeapSize succeeds afterwards)
            static int once; if (!once++) LOG("[mem] SetHeapSize %#zx + modules %#zx > app pool %#llx (used memory reported %#llx + bss %#zx)", size, image_bytes() - big_bss_bytes(),
                                              (unsigned long long)APP_POOL, (unsigned long long)DM_GAME_MEM_USED, big_bss_bytes());
            regs[0] = 0x10801; return 0;
        }
        int rc = 0;
        if (size > g_heap_cur) rc = mprotect(g_heap + g_heap_cur, size - g_heap_cur, PROT_READ | PROT_WRITE);
        else if (size < g_heap_cur) { madvise(g_heap + size, g_heap_cur - size, unmap_advice()); rc = mprotect(g_heap + size, g_heap_cur - size, PROT_NONE); }   // the pages back to the system now
        if (g_flag.svc) LOG("SetHeapSize %#zx -> base %p mprotect=%d errno=%d", size, g_heap, rc, errno);
        else if (size > g_heap_cur) LOG("[mem] heap %.2f GB (heap region %.2f GB)", size / 1073741824.0, g_heap_cap / 1073741824.0);
        g_heap_cur = size; scan_f32_start();
        regs[0] = 0; regs[1] = (uint64_t)g_heap; return 0;
    }
    case 0x02: regs[0] = 0; return 0;   // SetMemoryPermission
    case 0x03: regs[0] = 0; return 0;   // SetMemoryAttribute
    case 0x04: {  // MapMemory(dst, src, size): when creating a thread the SDK moves the stack on the heap into the stack region
        uint64_t dst = regs[0], src = regs[1], size = regs[2];
        pthread_mutex_lock(&g_map_lock);
        if ((uint8_t *)dst < g_stack || (uint8_t *)dst + size > g_stack + g_stack_cap || map_find(dst, size)) {
            pthread_mutex_unlock(&g_map_lock); LOG("MapMemory target invalid or in use %#llx+%#llx", dst, size); regs[0] = 0xDC01; return 0; }
        // Apple pages are 16K, Horizon pages 4K: the accessible region is extended to a 16K boundary (the extra pages opened are unused pages of the same region, semantics unaffected)
        uint64_t lo = dst & ~0x3FFFull, hi = (dst + size + 0x3FFF) & ~0x3FFFull;
        if (mprotect((void *)lo, hi - lo, PROT_READ | PROT_WRITE)) die("MapMemory mprotect errno=%d", errno);
        memcpy((void *)dst, (void *)src, size);   // move semantics: the source region is not accessed while mapped (Horizon makes it inaccessible)
        map_add(dst, size, src, 0x0B /*MappedMemory*/);
        pthread_mutex_unlock(&g_map_lock);
        if (g_flag.svc) LOG("MapMemory %#llx <- %#llx +%#llx", dst, src, size);
        regs[0] = 0; return 0;
    }
    case 0x05: {  // UnmapMemory(dst, src, size): contents are moved back to the source region; a 16K page may be shared with an adjacent mapping, permissions are not revoked
        uint64_t dst = regs[0], src = regs[1], size = regs[2];
        pthread_mutex_lock(&g_map_lock);
        int k = map_find(dst, size);
        if (!k || g_map[k - 1].base != dst || g_map[k - 1].size != size || g_map[k - 1].src != src) {
            pthread_mutex_unlock(&g_map_lock); LOG("UnmapMemory does not match a mapping %#llx+%#llx", dst, size); regs[0] = 0xD401; return 0; }
        memcpy((void *)src, (void *)dst, size);
        map_del(k - 1);
        pthread_mutex_unlock(&g_map_lock);
        regs[0] = 0; return 0;
    }
    case 0x06: {  // QueryMemory(MemoryInfo* out, PageInfo* pout, addr) → x1 = pageinfo
        uint64_t mi = regs[0], addr = regs[2];
        // MemoryInfo: base(0) size(8) state(0x10) attr(0x14) perm(0x18) ...
        uint8_t *a = (uint8_t *)addr;
        uint64_t base, size, state, perm;
        int k;
        pthread_mutex_lock(&g_map_lock);   // the registry branches read g_map; the other branches are cheap, so the lock simply spans the whole chain
        if (a >= g_heap && a < g_heap + g_heap_cur) { base=(uint64_t)g_heap; size=g_heap_cur; state=5/*Heap*/; perm=3; }
        else if ((k = map_find(addr, 1))) { base=g_map[k-1].base; size=g_map[k-1].size; state=g_map[k-1].state; perm=3; }
        else if (a >= g_as && a < g_as + RESERVE) {   // free: up to the adjacent mapping/heap boundary
            uint64_t lo = (uint64_t)g_as, hi = (uint64_t)g_as + RESERVE;
            if (a >= g_heap) lo = (uint64_t)g_heap + g_heap_cur;
            else if (hi > (uint64_t)g_heap) hi = (uint64_t)g_heap;
            for (int i = 0; i < g_nmap; i++) {
                uint64_t e = g_map[i].base + g_map[i].size;
                if (e <= addr && e > lo) lo = e;
                if (g_map[i].base > addr && g_map[i].base < hi) hi = g_map[i].base;
            }
            base=lo; size=hi-lo; state=0; perm=0; }
        else if (g_fake_rtld && a >= g_fake_rtld && a < g_fake_rtld + 0xC000) {   // the stand-in rtld (plugins: exlaunch counts the first module it finds as rtld)
            uint64_t r = (uint64_t)g_fake_rtld, i = (addr - r) >> 14; base = r + (i << 14); size = 0x4000; state = i == 2 ? 4 : 3; perm = i == 0 ? 5 : i == 1 ? 1 : 3; }
        else if (module_of(a)) {
            // Loaded module: report the regions in Horizon's layout -- code [0, ro) Code+RX, read-only [ro, data) Code+R, data and bss [data, patch area) CodeData+RW.
            // The SDK's C++ exception unwinding (nn::ro::detail::GetExceptionInfo) walks back from the PC over "Code+RX" regions to find the module start, forward over Code then CodeData to find its end, then reads MOD0 at the module start for .eh_frame_hdr.
            // Previously "the 4 KiB page around it, Code+RX" was reported: the backward walk ran on into other memory, found no MOD0 and aborted (Engage's IL2CPP throws a C++ exception for every managed exception).
            // The rewriter's patch area is reported as CodeData+RX: modules sit back to back in the host, and an executable patch area reported as Code+RX would merge the previous module into the backward walk
            // Modules with the patch area before the base (patch_off < 0): the patch area is reported alone as CodeData+RX, and data and bss run to the end of the image
            module_t *mm = module_of(a); uint64_t off = (uint64_t)(a - mm->base), mb = (uint64_t)mm->base;
            uint64_t ro = mm->ro_off ? mm->ro_off : mm->text_end, da = mm->data_off ? mm->data_off : ro, pa = mm->patch_off > 0 ? (uint64_t)mm->patch_off : mm->size;
            if (a < mm->base)  { base = mb + mm->patch_off; size = mm->patch_len; state = 4/*CodeData*/; perm = 5; }
            else if (off < ro) { base = mb;      size = ro;            state = 3/*Code*/;     perm = 5; }
            else if (off < da) { base = mb + ro; size = da - ro;       state = 3/*Code*/;     perm = 1; }
            else if (off < pa) { base = mb + da; size = pa - da;       state = 4/*CodeData*/; perm = 3; }
            else               { base = mb + pa; size = mm->size - pa; state = 4/*CodeData*/; perm = 5; }
        }
        else {
            // The address lies in "the current host thread's stack": report the whole stack (state 0xB = stack). When the SDK initializes the main thread record it queries here with the sp at that moment and takes the reported range as the main thread stack;
            // later nn::os::GetCurrentStackInfo asserts that sp is still inside that range and aborts if not. Previously every address outside the guest address space was reported as "the 4 KiB page containing it",
            // so the main thread stack was recorded as one page. Whether the sp at init and a later sp share a page depends on the absolute position of the host stack top, which moves with the total length of environment variables / launch arguments (a different environment occasionally aborts at startup).
            uint64_t top = (uint64_t)pthread_get_stackaddr_np(pthread_self()), ssz = pthread_get_stacksize_np(pthread_self());
            if (addr < top && addr >= top - ssz) { base = top - ssz; size = ssz; state = 0xB/*Stack*/; perm = 3; }
            // Other host memory: report "free, no permissions" (the 4 KiB page around it) as Horizon does for unmapped addresses. It used to report Code+RX, and GetExceptionInfo walking back from main merged on through host memory down to 0
            else if (g_dm_plugins) { qm_host_free(addr, &base, &size); state = 0; perm = 0; }   // (plugins: one block to the next known region, for exlaunch's walk)
            else { base=addr & ~0xFFFull; size=0x1000; state=0/*Free*/; perm=0; } }
        pthread_mutex_unlock(&g_map_lock);
        if (mi) { uint64_t *m=(uint64_t*)mi; m[0]=base; m[1]=size; ((uint32_t*)mi)[4]=state; ((uint32_t*)mi)[5]=0; ((uint32_t*)mi)[6]=perm; ((uint32_t*)mi)[7]=0; ((uint32_t*)mi)[8]=0; }
        regs[0] = 0; regs[1] = 0; return 0;
    }
    case 0x2C: case 0x2D: {  // MapPhysicalMemory / UnmapPhysicalMemory(addr, size): only allowed inside the alias region (used by the SDK's VammManager)
        uint8_t *a = (uint8_t *)regs[0]; size_t size = regs[1];
        if (a < g_alias || a + size > g_alias + g_alias_cap) { LOG("SVC %#x outside the alias region %p+%#zx", num, a, size); regs[0] = 0xD401; return 0; }
        // Profile mem_map_limit: a map that would take the process past the application pool fails with ResultLimitReached, as on Horizon (the pool less the used memory GetInfo reports).
        // Pokémon Legends: Z-A's nninitStartup allocates and frees everything allocatable (pool − 64 MB, mapped at the top of its StandardAllocator region: 12 GB, 4 GB after the cut in dm/tools/patch_nso.py); the SDK keeps the freed pages mapped
        // and maps new ones for later allocations, until a map fails: then it unmaps the cached block and retries (measured on the Mac: the refused 4 MB map at +0x43e2c000 was followed by
        // UnmapPhysicalMemory of the 3.15 GB block and the same map again). Without the limit the mapped total went past the pool in the first minute and the freed block stayed mapped.
        // Off by default: Ace Attorney Investigations Collection maps a little more than the 1 GB pool its profile reports
        if (DM_GAME_MEM_MAP_LIMIT && num == 0x2C) {
            pthread_mutex_lock(&g_phys_mu);
            int64_t need = alias_unmapped((uint64_t)(a - g_alias), size) << 12, room = (int64_t)APP_POOL - (int64_t)(g_heap_cur + DM_GAME_MEM_USED + big_bss_bytes()) - atomic_load(&g_alias_mapped);   // the pool less the used memory GetInfo reports
            if (need > room) {
                pthread_mutex_unlock(&g_phys_mu);
                static _Atomic int nref; if (atomic_fetch_add(&nref, 1) < 8) LOG("[mem] MapPhysicalMemory +%#zx refused: %.2f GB mapped, the application pool is full (ResultLimitReached, the SDK frees cached pages and retries)",
                                                                       size, atomic_load(&g_alias_mapped) / 1073741824.0);
                regs[0] = 0x10801; return 0;
            }
        }
        // Host pages are 16 KB, Horizon pages 4 KB: a map is rounded out to host pages (the extra neighboring 4K pages are inside the alias region and merely become writable early, harmless);
        // an unmap only reclaims host pages lying entirely inside the range (a partly covered page may still be used by an adjacent mapping, so it stays writable)
        uintptr_t pg = (uintptr_t)getpagesize(), lo = (uintptr_t)a, hi = (uintptr_t)a + size;
        uintptr_t mlo = num == 0x2C ? lo & ~(pg - 1) : (lo + pg - 1) & ~(pg - 1), mhi = num == 0x2C ? (hi + pg - 1) & ~(pg - 1) : hi & ~(pg - 1);
        int rc = 0;
        if (mhi > mlo) rc = num == 0x2C ? mprotect((void *)mlo, mhi - mlo, PROT_READ | PROT_WRITE)
                                        : (madvise((void *)mlo, mhi - mlo, unmap_advice()), mprotect((void *)mlo, mhi - mlo, PROT_NONE));
#ifdef __linux__
        // A map over a range that holds a mapping of the GPU driver's (a pool's pages moved there: nvn_vk.c mtl_pool_add, the mremap route) failed as a whole with EACCES on
        //   PowerVR (Arceus-Native-Android #22: "SVC 0x2c mprotect ... errno=13" at start). Mapping by mapping instead: the reserved (no access) pieces become writable, a
        //   mapping that is readable and writable already is left as it is, and only a piece that still refuses stops the game
        if (rc && num == 0x2C && errno == EACCES) {
            int bad = 0; FILE *mf = fopen("/proc/self/maps", "r"); char ln[512];
            while (mf && fgets(ln, sizeof ln, mf)) { unsigned long s0, e0; char pr[8] = "";
                if (sscanf(ln, "%lx-%lx %7s", &s0, &e0, pr) != 3 || e0 <= mlo || s0 >= mhi) continue;
                uintptr_t s1 = s0 > mlo ? s0 : mlo, e1 = e0 < mhi ? e0 : mhi;
                if (pr[0] == 'r' && pr[1] == 'w') continue;
                if (mprotect((void *)s1, e1 - s1, PROT_READ | PROT_WRITE)) bad = 1; }
            if (mf) fclose(mf);
            static int said; if (!said++) LOG("[mem] MapPhysicalMemory %p+%#zx: the range holds a mapping that refuses a change (errno 13): made writable piece by piece%s", a, size, bad ? ", one piece still refused" : "");
            if (!bad) rc = 0; else errno = EACCES;
        }
#endif
        if (rc) { if (DM_GAME_MEM_MAP_LIMIT && num == 0x2C) pthread_mutex_unlock(&g_phys_mu); die("SVC %#x mprotect %p+%#zx errno=%d", num, a, size, errno); }
        if (g_flag.svc) LOG("%sPhysicalMemory %p+%#zx", num == 0x2C ? "Map" : "Unmap", a, size);
        // how deep the alias region is used (one line per 256 MB crossed): for sizing the reservation and alias region (iOS caps a single reservation at 6 GB)
        if (num == 0x2C) { static _Atomic uint64_t hw; uint64_t end = (uint64_t)(a + size - g_alias), old = atomic_load(&hw);
            while (end > old && !atomic_compare_exchange_weak(&hw, &old, end)) {}
            if (end > old && end >> 28 != old >> 28) LOG("[mem] alias region mapped up to +%.2f GB (alias region %.2f GB)", end / 1073741824.0, g_alias_cap / 1073741824.0); }
        // Total actually mapped in the alias region (one line per 256 MB crossed, up or down): how much physical memory the game uses and whether it keeps growing. Counted with a page bitmap, only pages whose state really changed --
        // the SDK maps pages that are already mapped and unmaps ranges larger than what it mapped (Engage unmaps 0x1000000 and then 0x103f000 at the same address), so counting requested sizes went negative
        { int64_t d = alias_pages((uint64_t)(a - g_alias), size, num == 0x2C) << 12, before = atomic_fetch_add(&g_alias_mapped, d), after = before + d;
          if (DM_GAME_MEM_MAP_LIMIT && num == 0x2C) pthread_mutex_unlock(&g_phys_mu);
          if (before >> 28 != after >> 28) LOG("[mem] alias region mapped %.2f GB (application pool %.2f GB)", after / 1073741824.0, APP_POOL / 1073741824.0); }
        regs[0] = 0; return 0;
    }
    case 0x26: {  // Break(reason, ptr, size): SDK fatal abort
        uint32_t res = (regs[1] && regs[2] >= 4) ? *(uint32_t *)regs[1] : 0;
        module_t *mm = module_of((void *)regs[30]);
        static int nb;
        LOG("Break#%d reason=%#llx Result=%#x svc at %s+%#llx", ++nb, regs[0], res, mm ? mm->name : "?", orig_addr);
        dm_backtrace(regs[29]);
        if (regs[0] & 0x80000000ull) return 0;   // notification only, can continue
        _exit(42);
    }
    case 0x1E: { uint64_t t = guest_ns() * 12 / 625; regs[0] = g_dm_plugins ? t : 0; regs[1] = t; return 0; }   // GetSystemTick: Horizon returns the tick in x0. Kept at 0 for the games themselves (as tested); a mod's code plugin gets the real value: exlaunch seeds its random ASLR pick from it, and with 0 every pick was the same and its start-up spun forever (Compass, 12-17)
    case 0x27: {  // OutputDebugString(str, len)
        if (g_flag.dbg) fprintf(stderr, "[guest] %.*s\n", (int)regs[1], (char *)regs[0]);
        regs[0] = 0; return 0;
    }
    case 0x29: {  // GetInfo(out*, id, handle, subid) → x1 = value
        uint64_t id = regs[1], v = 0;
        switch (id) {
        case I_CoreMask: v = 7; break;
        case I_PriorityMask: v = 0; break;
        case I_AliasAddr: v = (uint64_t)g_alias; break;   case I_AliasSize: v = g_alias_cap; break;
        case I_HeapAddr:  v = (uint64_t)g_heap;  break;   case I_HeapSize:  v = g_heap_cap;  break;
        case I_AslrAddr:  v = (uint64_t)g_as;    break;   case I_AslrSize:  v = RESERVE;     break;
        case I_StackAddr: v = (uint64_t)g_stack; break;   case I_StackSize: v = g_stack_cap; break;
        case I_TotalMem: case I_TotalNonSys: v = APP_POOL; break;
        case I_UsedMem:  case I_UsedNonSys:  v = g_heap_cur + DM_GAME_MEM_USED + big_bss_bytes();   // profile mem_used, 64 MB unless the game needs more (see mem_used in dm/games/README.md)
                                             // with mem_map_limit, the pages mapped in the alias region count too, as on Horizon (the limit in MapPhysicalMemory is the pool less this)
                                             if (DM_GAME_MEM_MAP_LIMIT) v += (uint64_t)atomic_load(&g_alias_mapped); break;
        case I_SysResTotal: v = 0x2000000; break; case I_SysResUsed: v = 0x400000; break;
        case I_DebuggerAttached: v = 0; break;
        case I_RandomEntropy: { uint64_t dm_entropy64(void); v = dm_entropy64(); break; }   // a deterministic stream when DM_DETCLOCK is on (hle_os.c)
        case I_ProgramId: { uint64_t dm_program_id(void); v = dm_program_id(); break; }   // default from the game profile's program_id; DM_PROGRAM_ID=hex overrides
        case I_IsApplication: v = 1; break;
        case I_UserExcAddr: { static _Alignas(0x1000) uint8_t ctx[0x1000]; v = (uint64_t)ctx; break; }   // user exception context area: newer SDKs' SetDyingMessageRegion writes to +0x1c0 (0 would write through a null pointer)
        case 65001: v = g_dm_plugins ? 0xFFFF8001 : 0; break;   // Mesosphere's InfoType_MesosphereCurrentProcess: this process's handle (exlaunch cur_proc_handle.cpp; only with a plugin loaded)
        default: v = 0; break;
        }
        regs[0] = 0; regs[1] = v; return 0;
    }
    case 0x74: case 0x75: return procmem_svc(num, regs);   // Map / UnmapProcessMemory: mod plugins' writable code views
    default:
        if (!g_seen[num & 0xff]) { g_seen[num & 0xff] = 1; LOG("SVC %#x x0=%#llx x1=%#llx x2=%#llx (placeholder returns success)", num, regs[0], regs[1], regs[2]); }
        regs[0] = 0; return 0;
    }
}
