#!/usr/bin/env python3
# Scarlet / Violet's textures for tex_prefill (dm/gfx/tex/tex_prefill.c), which cannot read Trinity's packs itself: almost every file is in arc/data.trpfs (FlatBuffers,
# indexed by arc/data.trpfd) and Oodle-compressed, and Oodle's decoder is not open source. Each file is decoded by the game's own decoder (dmoodle running the
# rewritten modules, hle_oodle.c DM_OODLE_SERVE=BNTX: files that are not textures come back empty, never over the pipe) and every BNTX is handed to tex_prefill on
# its stdin (u64 length, the bytes; 0 ends). The FlatBuffers layout is shader_split.py's trpfs_jobs / trinity_shaders.
# Usage: tex_prefill_trinity.py --romfs <RomFS> --tool <tex_prefill> --oodle <dmoodle> --modules <rewritten modules> --out <pack> [-- <more tex_prefill options>]
#   Progress on stdout as "PROGRESS <packs done>/<packs>"; tex_prefill's own lines follow. Exit 4: the GPU samples BC itself, 6: the engine decodes them there (tex_prefill --gpu-check-only)
import argparse, os, struct, subprocess, sys, threading

ONEPACK = b'ONEPACK\0'
def fb_field(d, t, i):
    vt = t - struct.unpack_from('<i', d, t)[0]
    if 4 + 2 * i >= struct.unpack_from('<H', d, vt)[0]: return None
    off = struct.unpack_from('<H', d, vt + 4 + 2 * i)[0]
    return t + off if off else None
def fb_vec(d, t, i):
    p = fb_field(d, t, i)
    if p is None: return 0, 0
    p += struct.unpack_from('<I', d, p)[0]
    return p + 4, struct.unpack_from('<I', d, p)[0]
def fb_refs(d, t, i):
    st, n = fb_vec(d, t, i)
    return [st + 4 * k + struct.unpack_from('<I', d, st + 4 * k)[0] for k in range(n)]
def fb_root(d, at=0): return at + struct.unpack_from('<I', d, at)[0]

def packs_of(path):
    """the offsets of every pack in a data.trpfs (its root table: 0 pack name hashes, 1 pack offsets)"""
    import mmap
    with open(path, 'rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as d:
        if d[:8] != ONEPACK: return []
        sr = fb_root(d, struct.unpack_from('<Q', d, 8)[0]); st, n = fb_vec(d, sr, 1)
        return list(struct.unpack_from(f'<{n}Q', d, st))

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--romfs', required=True); ap.add_argument('--tool', required=True); ap.add_argument('--oodle', required=True)
    ap.add_argument('--modules', required=True); ap.add_argument('--out', required=True)
    ap.add_argument('--no-gpu-check', action='store_true', help='convert whatever the GPU (a test on a PC)')
    argv = sys.argv[1:]; extra = []
    if '--' in argv: i = argv.index('--'); argv, extra = argv[:i], argv[i + 1:]
    a = ap.parse_args(argv)
    if not a.no_gpu_check:
        chk = subprocess.run([a.tool, '--gpu-check-only'], capture_output=True, text=True)
        sys.stdout.write(chk.stdout); sys.stdout.flush()
        if chk.returncode in (4, 6): return chk.returncode
    files = []
    for dp, dn, fn in os.walk(a.romfs):
        for f in fn:
            p = os.path.join(dp, f)
            if f.endswith('.trpfs') and os.path.exists(p[:-1] + 'd'): files.append(p)
    if not files: print('no Trinity packs under', a.romfs, flush=True); return 3
    jobs = [(p, off) for p in files for off in packs_of(p)]
    pre = subprocess.Popen([a.tool, '--stdin', '--out', a.out] + extra, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=False)
    def relay():
        for line in pre.stdout: sys.stdout.write(line.decode('utf-8', 'replace')); sys.stdout.flush()
    rt = threading.Thread(target=relay, daemon=True); rt.start()
    oo = subprocess.Popen([a.oodle, a.modules], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, env=dict(os.environ, DM_OODLE_SERVE='BNTX'))
    def decode(comp, n):
        oo.stdin.write(struct.pack('<QQ', len(comp), n)); oo.stdin.write(comp); oo.stdin.flush()
        got, = struct.unpack('<Q', oo.stdout.read(8))
        if got == (1 << 64) - 1: return None   # (not a texture)
        if got != n: raise RuntimeError(f'the game\'s Oodle decoder failed on a {len(comp)} -> {n} byte file')
        return oo.stdout.read(n)
    import mmap
    sent = 0; last = -1; maps = {}
    try:
        for k, (path, off) in enumerate(jobs):
            if path not in maps: f = open(path, 'rb'); maps[path] = (f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ))
            d = maps[path][1]; pr = fb_root(d, off)
            for t in fb_refs(d, pr, 1):   # a pack's files: {1 compression i8 (3 = Oodle), 3 length u64, 4 data [u8]}
                c, ln = fb_field(d, t, 1), fb_field(d, t, 3)
                comp, n = (struct.unpack_from('<b', d, c)[0] if c is not None else 0), (struct.unpack_from('<Q', d, ln)[0] if ln is not None else 0)
                st, sz = fb_vec(d, t, 4)
                if n < 0x40: continue
                if comp == 3: data = decode(d[st:st + sz], n)
                elif sz == n and d.find(b'BNTX', st, st + sz) >= 0: data = d[st:st + sz]
                else: continue
                if data is None or b'BNTX' not in data: continue   # (tex_prefill finds each BNTX in it: some files hold theirs past a header)
                pre.stdin.write(struct.pack('<Q', len(data))); pre.stdin.write(data); sent += 1
            pct = (k + 1) * 100 // len(jobs)
            if pct != last: last = pct; print(f'PROGRESS {k + 1}/{len(jobs)}', flush=True)
        pre.stdin.write(struct.pack('<Q', 0))
    except BrokenPipeError: pass   # (tex_prefill stopped: its exit says why)
    finally:
        try: pre.stdin.close()
        except BrokenPipeError: pass
        oo.stdin.close(); oo.wait()
        for f, m in maps.values(): m.close(); f.close()
    rc = pre.wait(); rt.join(5)
    print(f'textures handed over: {sent}', flush=True)
    return rc

if __name__ == '__main__': sys.exit(main())
