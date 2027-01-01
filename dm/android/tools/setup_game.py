#!/usr/bin/env python3
# The game's setup from the player's own dump, on the phone (the app's setup screen runs it with the Python it ships) or on Linux (the reference run):
#   1. unpack: nx_extract (LibHac, built for the platform) merges the update over the base game → ExeFS / RomFS; DLC → aoc/<n>
#   2. rewrite: patch_nso.py, Android target, for every module the profile loads → patched/
#   3. shaders: shader_split.py (the shaders inside RomFS) → dmsh_build.py in SPIR-V-only mode (the translator and spirv-cross built for the platform)
#      → vk_meta.py (the replay's reflection) → spv_pak.py → shaders.pak
#   4. the rest: shader_map.tsv from the profile, fonts (the phone's own font as the standard font, the button-icon font shipped with the app)
# The game ends up in <out>: RomFS/, patched/, shaders.pak, shader_map.tsv, font/, aoc/ (what android_main.c reads). Progress goes to stdout as lines
#   "STEP <n>/<total> <what>" and "DONE" / "FAILED <why>"; details go to <work>/setup.log.
#        setup_game.py --captures <dir> --out <game dir> --work <scratch dir> --bin <dir>: translate the shaders the game built in memory and a run saved
#          (nvn_vk.c mtl_shader_seen: <key>.ctl / <key>.code), into the same shader set, and pack it again; the game picks them up at its next start
#   A Switch 2 dump in one .nup file (--base <.nup>, no --keys): step 1 unpacks it itself (nup_read.py: no keys, every file checked against its SHA-256), and the
#   profile is the one of the program it holds (main.npdm's program ID, dm/games/<program ID>); a profile with setup_until unpack stops there (unpack_nup)
# Usage: setup_game.py --keys <dir with prod.keys [title.keys]> --base <.nsp|.xci> [--update <.nsp>] [--dlc <.nsp> ...] --out <game dir> --work <scratch dir>
#        setup_game.py --base <.nup> --out <game dir> --work <scratch dir> --bin <dir> ...
#                      --bin <dir with nx_extract, dmsh_xlate, spirv-cross> [--ext-font <nintendo_ext.ttf>] [--std-font <ttf>]
# Environment: DM_GAME (the profile: the app's game, SetupActivity passes it; default 01008DB008C2C000, Pokémon Shield), J (jobs)
import argparse, glob, hashlib, os, re, shutil, signal, struct, subprocess, sys, threading, time, zlib

HERE = os.path.dirname(os.path.abspath(__file__)); DM = os.path.normpath(os.path.join(HERE, '../..'))
GAME = os.environ.setdefault('DM_GAME', '01008DB008C2C000')
sys.path.insert(0, os.path.join(DM, 'games')); import game as _game
sys.path.insert(0, HERE); import nup_read
PROFILE = _game.load()
NAME = PROFILE.get('name')

_TOOLS = None
def chain_tool(name):
    """dmsh_chain.py / dmsh_build.py of this game's shader chain generation (dm/gfx/chains/chain_tree.py, the profile's xlate_chain): dm/gfx/tools itself when it
    is that generation (an APK carries its game's generation there, named in gfx/tools/CHAIN; a checkout's live tools for a game on them), else a tool tree with
    the generation's frozen files, made once a run in the temp folder (a checkout setting up Legends: Arceus or Scarlet / Violet: the translator before FMZ)"""
    global _TOOLS
    if _TOOLS is None:
        live = os.path.join(DM, 'gfx/tools'); mark = os.path.join(live, 'CHAIN'); chains = os.path.join(DM, 'gfx/chains')
        have = open(mark).read().strip() if os.path.isfile(mark) else ''
        _TOOLS = live
        if os.path.isdir(chains):   # (an APK has no gfx/chains: its gfx/tools is the generation already)
            sys.path.insert(0, chains); import chain_tree
            gen = chain_tree.gen_of(PROFILE)
            if gen != have:
                import tempfile; t = os.path.join(tempfile.gettempdir(), f'dm-chain-{gen or "live"}-{os.getpid()}')
                _TOOLS = os.path.join(chain_tree.materialize(gen, t), 'gfx/tools')
                print(f'shader tools: chain generation {gen or "live"} ({_TOOLS})', flush=True)
        else:   # an APK: a family member with a generation of its own (a Switch 2 program) has its tool tree in dm/chains/<generation> (build_apk.py)
            gen = own_gen()
            alt = os.path.join(DM, 'chains', gen, 'gfx/tools')
            if gen != have and os.path.isdir(alt):
                _TOOLS = alt; print(f'shader tools: chain generation {gen} ({_TOOLS})', flush=True)
    return os.path.join(_TOOLS, name)

def own_gen():
    """the running profile's generation, as chain_tree.gen_of (an APK carries no chain_tree.py): its xlate_chain, else that of the profile it takes its tables from"""
    v = PROFILE.get('xlate_chain', '')
    if not v and PROFILE.get('tables_from', ''): v = _game.load(PROFILE.get('tables_from')).get('xlate_chain', '')
    return v

def xlate_tool(a):
    """the phone translator of the tools chain_tool picked: an APK's second generation brings its own (libdmsh_xlate_<generation>.so, linked as dmsh_xlate_<generation>
    in --bin by SetupActivity.binDir); dmsh_xlate otherwise"""
    chain_tool('dmsh_chain.py'); gen = own_gen()
    if gen and _TOOLS == os.path.join(DM, 'chains', gen, 'gfx/tools'):
        p = os.path.join(a.bin, 'dmsh_xlate_' + gen.replace('-', '_'))
        if not os.path.exists(p): raise RuntimeError(f'this app has the shader tools of chain generation {gen} but not its translator ({os.path.basename(p)})')
        return p
    return os.path.join(a.bin, 'dmsh_xlate')

def write_runtime_shader_map(found_map, profile_map, output):
    """Use shader locations found in this dump, retaining profile slots for runtime-captured shaders."""
    with open(found_map, encoding='utf-8') as f: rows = f.readlines()
    keys = set()
    for line in rows:
        c = line.rstrip('\n').split('\t')
        if len(c) > 4 and not line.startswith('#'): keys.add(c[3])
    with open(profile_map, encoding='utf-8') as f:
        for line in f:
            c = line.rstrip('\n').split('\t')
            if len(c) > 4 and c[3] not in keys and c[4].startswith('/nvn_capture/'):
                rows.append(line)
    with open(output, 'w', encoding='utf-8') as f: f.writelines(rows)

def watch_translation(found_map, work, built, stop):
    """'PROGRESS done/total' lines for the setup screen (SetupActivity.runSetup) while dmsh_build.py runs: it prints nothing until the end, and a phone takes hours.
    Counted from what it writes (left unchanged, since any edit to it changes the shader chain version): every shader's SPIR-V in its dmsh_* scratch dir,
    the vertex shaders' GL depth variants in gl_depth/ there, then every shader's reflection json in the cache"""
    n = vs = 0
    with open(found_map, encoding='utf-8') as f:
        for line in f:
            c = line.rstrip('\n').split('\t')
            if len(c) > 4 and not line.startswith('#') and c[0] != 'package': n += 1; vs += c[2] == 'vertex'
    total, shown = 2 * n + vs, -1
    def count(d, end):
        try: return sum(e.name.endswith(end) for e in os.scandir(d))
        except OSError: return 0
    while not stop.wait(5):
        done = sum(count(d, '.spv') + count(os.path.join(d, 'gl_depth'), '.spv') for d in glob.glob(os.path.join(work, 'dmsh_*'))) + count(built, '_b.json')
        done = min(done, total - 1)   # the map also lists shaders that wait for capture, so the count can fall short of it: 100% is the step's end
        if done != shown: shown = done; print(f'PROGRESS {done}/{total}', flush=True)

def watch_files(d, end, total, stop):
    """'PROGRESS done/total' lines while a step writes one file per shader into d (vk_meta.py: a .vkr for each .spv); it prints nothing until it ends"""
    shown = -1
    while not stop.wait(5):
        try: done = sum(e.name.endswith(end) for e in os.scandir(d))
        except OSError: done = 0
        done = min(done, total - 1)
        if done != shown: shown = done; print(f'PROGRESS {done}/{total}', flush=True)

def distinct_shaders(found_map, pkg, fact_tables, never, out_map):
    """The shaders that are another shader's program under a different key are left out of the map the shader build reads (out_map), so each distinct program is
    translated once; → {left-out key: the key translated for it}. About half of Sword / Shield's 38,501 shaders are such repeats (census 2026-11-22: 18,689
    distinct, 0 exceptions). Two shaders are the same program when everything the translation reads of them is the same: the stage, the code area (with the
    c1 tables in it), the control section (the transform feedback layout is read from it) and their rows in the answer tables. The control sections of such
    repeats differ only in the 8 bytes at +0x7d0, which nothing reads, so those are left out of the comparison. Shaders inside the game's main program, shaders
    that wait for capture and shaders with a hand-written replacement (never) are always kept. The shader build itself is unchanged (any edit to it changes the
    shader chain version): it only gets a shorter map"""
    facts = {}
    for t in fact_tables:
        if not os.path.isfile(t): continue
        for ln in open(t, encoding='utf-8'):
            if ln.strip() and not ln.startswith('#'): k, _, v = ln.rstrip('\n').partition('\t'); facts.setdefault(k, []).append(v)
    first, same, kept, lines = {}, {}, set(), []; pack = (None, b'', [])
    for ln in open(found_map, encoding='utf-8'):
        c = ln.rstrip('\n').split('\t')
        if len(c) <= 4 or c[0] == 'package' or c[0].startswith('#'): lines.append(ln); continue
        key = c[3]
        if key in same: continue
        fp = None
        if key not in kept and key not in never and c[0].endswith('.bin') and c[1].isdigit() and os.path.isfile(os.path.join(pkg, c[0])):
            if pack[0] != c[0]:
                d = open(os.path.join(pkg, c[0]), 'rb').read(); pack = (c[0], d, [m.start() for m in re.finditer(b'BTCDBTCD', d)])
            _, d, at = pack; k = int(c[1])
            if k < len(at):
                rec = d[at[k]:at[k + 1] if k + 1 < len(at) else len(d)]; ci = rec.find(bytes.fromhex('34127698'))
                if ci >= 0x38 and len(rec) >= ci + 0x7d8:
                    ctl = bytearray(rec[ci:ci + 0x880]); ctl[0x7d0:0x7d8] = bytes(8)
                    fp = hashlib.sha256(b'\0'.join([c[0][:2].encode(), str(ci).encode(), rec[0x38:ci], bytes(ctl), '\n'.join(facts.get(key, [])).encode()])).digest()
        if fp is not None and fp in first: same[key] = first[fp]; continue
        if fp is not None: first[fp] = key
        kept.add(key); lines.append(ln)
    with open(out_map, 'w', encoding='utf-8') as f: f.writelines(lines)
    return same

def share_translated(vk, same):
    """Each left-out shader gets the files of the one translated for it (distinct_shaders): its SPIR-V, the vertex shaders' GL depth variant and the reflection,
    which hold nothing of the key. A link where the storage has them (no bytes written), else a copy; → how many shaders got theirs"""
    n = 0
    for key, rep in same.items():
        got = False
        for end in ('.spv', '.gl.spv', '.vkr'):
            src = os.path.join(vk, rep + end); dst = os.path.join(vk, key + end)
            try: os.remove(dst)
            except FileNotFoundError: pass
            if not os.path.isfile(src): continue
            try: os.link(src, dst)
            except OSError:   # (some storage makes the link and still reports an error: copying onto it then fails as the same file, #320)
                if os.path.lexists(dst): os.remove(dst)
                shutil.copyfile(src, dst)
            got = got or end == '.spv'
        n += got
    return n

def translated_mark(work):
    return os.path.join(work, 'translated.json')

def found_digest(work):
    """What the shader scan found, as one hash: a translation made for the same list (and chain) can be kept by the next setup of the same dump"""
    try: return hashlib.sha256(open(os.path.join(work, 'shader_map.found.tsv'), 'rb').read()).hexdigest()
    except OSError: return ''

def translation_kept(work, chain):
    """A fresh setup of the dump the last one translated (the same shaders, the same chain): its translated shaders are kept and only what is missing is
    translated, instead of hours of translating everything again (#100: a setup stopped after the translation was all done)"""
    import json
    try: m = json.load(open(translated_mark(work), encoding='utf-8'))
    except (OSError, ValueError): return False
    return m.get('chain') == chain and m.get('found') == found_digest(work) and bool(m.get('found'))

def explain_failure(log_path, files):
    """The unpacker's known failures in words a player can act on (from the end of setup.log), and whether setting up anyway (--allow-damaged) can get past
    it; ('', False) when it is none of them"""
    try:
        with open(log_path, encoding='utf-8', errors='replace') as f: tail = f.read()[-8000:]
    except OSError: return '', False
    run = tail[tail.rfind('$ '):] if '$ ' in tail else tail   # the last run only: an older failure higher up the log is not this one
    names = [os.path.basename(f) for f in files]
    m = re.search(r'Exception: (.+?) is incomplete: it has (\d+) of its (\d+) bytes \(([\d.]+)%\)', run)
    if m:
        return (f'{m.group(1)} is incomplete: it holds {int(m.group(2)) / (1 << 30):.2f} GB of its {int(m.group(3)) / (1 << 30):.2f} GB ({m.group(4)}%). '
                'It was cut short while being copied or downloaded: copy the whole file again, then set up again'), False
    m = re.search(r'\[RED\] damaged: (the update|the base game|your game file) fails its hash check', run)
    if m:
        who = {'the update': 'your update file', 'the base game': 'your base game file', 'your game file': 'your game file'}[m.group(1)]
        return (f'{who} is damaged, or the update does not belong to this base game: its data fails the checksum stored inside it (2002-4604). '
                'Copy it again in full or dump it again from your Switch. "Set up anyway" tries to go on regardless, but the game may then not start'), True
    m = re.search(r'\[RED\] the NSP is damaged: (\d+) files fail', run)
    if m:
        return (f'{m.group(1)} of the game\'s files are damaged in your dump: they fail the checksum stored inside it (2002-4604). Copy your files again in full or dump them '
                'again from your Switch. "Set up anyway" keeps the damaged files as they are: the game may crash where it uses them'), True
    if '2002-4604' in run or 'Hash error' in run or 'VerificationFailed' in run or 'LinkedListEmpty' in run:
        return ('one of your files is damaged: its data does not match the checksum stored inside it. A file cut short or corrupted while being copied or downloaded '
                'does this: copy it again in full, or dump it again from your Switch, then set up again'), True
    if 'MissingKeyException' in run or 'KeyNotFound' in run or 'Unable to decrypt' in run or 'key' in run.lower() and 'missing' in run.lower():
        return 'a key your dump needs is not in your prod.keys / title.keys: dump the keys again from the same Switch (newer system versions add keys)', False
    if 'No space left' in run or 'ENOSPC' in run:
        return 'the phone ran out of storage while unpacking: free some space and set up again', False
    if 'is not an NSP or XCI' in run or 'has a damaged header' in run:
        return 'one of your files is not a Switch game file (.nsp / .xci), or its header is damaged: choose your dump files again', False
    if 'no base game program' in run:
        return 'none of your files is the base game: choose the base game (.nsp / .xci) too, with the update', False
    return '', False

def nup_words(e):
    """A .nup failure (nup_read.Error) in words a player can act on"""
    m = re.search(r'(.+?) is incomplete: it has (\d+) of its (\d+) bytes \(([\d.]+)%\)', str(e))
    if m:
        return (f'{m.group(1)} is incomplete: it holds {int(m.group(2)) / (1 << 30):.2f} GB of its {int(m.group(3)) / (1 << 30):.2f} GB ({m.group(4)}%). '
                'It was cut short while being copied or downloaded: copy the whole file again, then set up again')
    if isinstance(e, nup_read.Damaged):
        return f'your .nup file is damaged ({e}). Copy it again in full or dump it again, then set up again'
    return f'your .nup file cannot be read: {e}'

def unpack_nup(a, ex, aoc, log, env):
    """Step 1 for a .nup (a Switch 2 dump in one file, nup_read.py): no keys and no nx_extract. The program it holds (its main.npdm's ACI0 program ID) picks the
    profile, dm/games/<program ID>; none there is said in words. Writes what nx_extract writes: <ex>/ExeFS, <ex>/RomFS, <ex>/control.nacp and icon.jpg (from the
    package's meta block), each DLC's RomFS into <aoc>/<index>. A profile with setup_until unpack (a program whose code or shaders the later steps cannot take yet)
    stops the setup right after, saying so; the unpacked game stays in <ex>, and a later run on the same file does not unpack it again (<ex>/nup.json: the
    container's TOC hash and package, then ExeFS checked against its SHA-256s and every RomFS file's size). → (the chosen files, the program ID, its name)"""
    global PROFILE, NAME
    if a.update or a.dlc: raise RuntimeError('a .nup file holds the whole game (its update and DLC too): choose it alone, without other files')
    log.write(f'selected file:\n  {a.base} ({os.path.getsize(a.base)} bytes): a NUP container, read by nup_read.py (LZ4: {"lz4.block" if nup_read._lz4 else "pure Python"})\n')
    try:
        n = nup_read.Nup(a.base)
    except nup_read.Error as e: raise RuntimeError(nup_words(e)) from None
    with n:
        try: pid, k, dlc, aoc_base = nup_read.scan(n)
        except nup_read.Error as e: raise RuntimeError(nup_words(e)) from None
        gid = f'{pid:016X}'
        nacp, icon = nup_read.control(k)
        name = (nacp[:0x200].split(b'\0')[0].decode('utf-8', 'replace') if nacp else '') or 'a game'
        if pid >> 56 == 0x04: name += ' for Nintendo Switch 2'
        log.write(f'{n.name}: {len(n.packages)} package(s), {len(n.files)} files; set up: {k.name} (version {k.version}) of program {gid}, {name}'
                  + (f', {len(dlc)} DLC' if dlc else '') + '\n')
        if not (_game.find_dir(gid) / 'game.tsv').exists():
            raise RuntimeError(f'your file is {name} (program {gid}): this app version has no game profile for that program, so it cannot set it up')
        PROFILE = _game.load(gid); NAME = PROFILE.get('name'); env['DM_GAME'] = os.environ['DM_GAME'] = gid
        rom = nup_read.romfs_of(k)
        trees = [(k.exefs, os.path.join(ex, 'ExeFS'), True), (rom, os.path.join(ex, 'RomFS'), False)]
        if any(1 in n.codecs(d) for d, _, _ in trees + [(p.romfs, '', False) for p in dlc.values()]) and nup_read._zstd() is None:
            raise RuntimeError('your .nup file stores files compressed with zstd, which this app version cannot read: pack it again with LZ4 or uncompressed')
        mark = os.path.join(ex, 'nup.json'); stamp = {'toc': n.toc_sha.hex(), 'package': k.index, 'size': len(n.mm)}
        def kept():
            import json
            try:
                with open(mark, encoding='utf-8') as f:
                    if json.load(f) != stamp: return False
            except (OSError, ValueError): return False
            for d, dst, small in trees:
                for rel, i in n.walk(d):
                    if small and rel.startswith('.'): continue
                    f = os.path.join(dst, *rel.split('/'))
                    try:
                        if os.path.getsize(f) != n.files[i][1]: return False
                        if small:
                            with open(f, 'rb') as h:
                                if hashlib.sha256(h.read()).digest() != n.files[i][2]: return False
                    except OSError: return False
            return True
        shutil.rmtree(aoc, ignore_errors=True)
        bad = []
        if kept(): log.write(f'the game unpacked from this file by an earlier setup is kept ({ex})\n')
        else:
            if os.path.isdir(ex): shutil.rmtree(ex)
            os.makedirs(ex)
            total = sum(n.tree_bytes(d) for d, _, _ in trees) + sum(n.tree_bytes(p.romfs) for p in dlc.values())
            need = total + (1 << 30)
            try: free = shutil.disk_usage(a.work).free; log.write(f'free space at extraction start: {free} bytes, {total} bytes to unpack\n')
            except OSError as e: free = None; log.write(f'free-space check failed: {e}\n')
            if free is not None and free < need:
                raise RuntimeError(f'not enough free storage: the setup needs about {need / (1 << 30):.1f} GB free and the phone has {free / (1 << 30):.1f} GB. '
                                   'Free some space (or delete files you copied into the app), then set up again')
            shown, t0 = [-1], time.time()
            def progress(base):   # 'PROGRESS done/total' (MB) for the setup screen, once a percent
                def p(x, _):
                    pct = (base + x) * 100 // max(total, 1)
                    if pct != shown[0]: shown[0] = pct; print(f'PROGRESS {(base + x) >> 20}/{max(total >> 20, 1)}', flush=True)
                return p
            jobs = trees + [(p.romfs, os.path.join(aoc, str(tid - aoc_base)), False) for tid, p in sorted(dlc.items())]
            done = 0
            try:
                for d, dst, small in jobs:
                    bad += [os.path.join(dst, r) for r in nup_read.extract_tree(n, d, dst, progress(done), a.allow_damaged, skip_dot=small)]
                    done += n.tree_bytes(d)
            except nup_read.Damaged as e:
                print('OFFER allow-damaged', flush=True)   # the setup screen offers "Set up anyway"
                raise RuntimeError(nup_words(e) + '. "Set up anyway" keeps the damaged files as they are: the game may crash where it uses them') from None
            except nup_read.Error as e: raise RuntimeError(nup_words(e)) from None
            dt = max(time.time() - t0, 1e-3)
            log.write(f'unpacked {total} bytes in {dt:.1f} s ({total / dt / (1 << 20):.0f} MB/s)\n')
            for f in bad: log.write(f'[RED] damaged, written as read (--allow-damaged): {f}\n')
            if not bad:
                import json
                with open(mark, 'w', encoding='utf-8') as f: json.dump(stamp, f)
        for fname, data in (('control.nacp', nacp), ('icon.jpg', icon)):
            p = os.path.join(ex, fname)
            if data:
                with open(p, 'wb') as f: f.write(data)
            elif os.path.exists(p): os.remove(p)
    if PROFILE.get('setup_until', '') == 'unpack':
        raise RuntimeError(f'{name} is unpacked and checked, but this app version cannot set it up further yet: '
                           + PROFILE.get('setup_note', 'the next steps (the code and the shaders) do not support this program yet') + '. Nothing of your game was changed')
    return [a.base], pid, name

def main():
    global PROFILE, NAME   # (the dump can name another game of the app: --games)
    ap = argparse.ArgumentParser()
    ap.add_argument('--keys'); ap.add_argument('--base'); ap.add_argument('--captures'); ap.add_argument('--update'); ap.add_argument('--dlc', action='append', default=[])
    ap.add_argument('--out', required=True); ap.add_argument('--work', required=True); ap.add_argument('--bin', required=True)
    ap.add_argument('--ext-font'); ap.add_argument('--std-font'); ap.add_argument('--games'); ap.add_argument('--root')
    ap.add_argument('--allow-damaged', action='store_true', help='the unpacker writes files that fail their hash check as read (the setup screen: Set up anyway)')
    ap.add_argument('--live', help='with --captures, while the game runs: the translated shaders also go into this folder for the engine to load at once (nvn_vk.c live_check)')
    ap.add_argument('--mod-shaders', help="the RomFS folders of the mods that are on, ':'-separated: their new shaders translated into the pack")
    ap.add_argument('--shaders-only', action='store_true', help='translate the shaders again from the game already set up in --out (its RomFS and patched/main.patched.bin): '
                    'no dump and no keys, for an app version whose shader translation changed')
    ap.add_argument('--scratch', help='the folder for the shader steps\' many small files (the scan\'s packages, the translation, its cache, the reflection, the raw pack): the app\'s private storage, where a file costs a fraction of what it does in shared storage (#262: 10,000 small files written in 0.5 s there, 26 s in /sdcard); default --work')
    ap.add_argument('--installed', help='the folder of an installed app\'s APKs that already hold this game (assets/game: RomFS and the rewritten code; the Legends: Arceus app built on a PC): set up from them instead of a dump')
    ap.add_argument('--mod-plugins', help="the mods folder: each mod's exefs/subsdkN (an exlaunch code plugin) rewritten for this phone into <mod>/exefs/.dm (android_main.c mods_plugins)")
    ap.add_argument('--tex-prefill', action='store_true', help='only convert the textures for a GPU without BC (tex_prefill) for the game set up in --out')
    ap.add_argument('--flat-normals', action='store_true', help='only make the profile\'s flat normal maps (flat_normals: Legends: Arceus "No reflections") for the game set up in --out')
    ap.add_argument('--resume', action='store_true', help='go on from the shader translation when an earlier run of this setup got that far (resume.json in --work)')
    ap.add_argument('--hires-romfs', help='the profile\'s higher-resolution textures (hires_s2.txt: Legends: Z-A, from the Switch 2 Edition): that edition\'s .nup file, or its RomFS folder (or the '
                    'folder holding romfs/, or its arc/data.trpfs), from the player\'s own dump; with --hires-only, onto the game already set up in --out')
    ap.add_argument('--hires-only', action='store_true', help='only put the --hires-romfs textures into the game set up in --out')
    ap.add_argument('--hires-undo', action='store_true', help='take the higher-resolution textures out of the game set up in --out')
    a = ap.parse_args()
    if a.hires_only or a.hires_undo: return hires(a, undo=a.hires_undo)
    if a.mod_shaders is not None: return mod_shaders(a)
    if a.mod_plugins is not None: return mod_plugins(a)
    if a.flat_normals: return flat_normals(a)
    if a.tex_prefill:
        try: return tex_prefill(a)
        except Exception as e:   # (marked as tried, or every start would run it again)
            os.makedirs(os.path.join(a.out, 'texcache'), exist_ok=True); open(os.path.join(a.out, 'texcache', 'prefill.done'), 'w').write(f'{TEX_PREFILL_VERSION} failed {type(e).__name__}\n'); raise
    if a.games and not a.root: ap.error('--games needs --root')
    if a.captures:
        if a.live: live_yield()
        return captures(a)
    if not a.shaders_only and not (a.installed or (a.keys and a.base) or (a.base and nup_read.is_nup(a.base))):
        ap.error('--keys and --base are needed (--base alone for a .nup, or --installed, --captures, or --shaders-only)')
    os.makedirs(a.work, exist_ok=True); os.makedirs(a.out, exist_ok=True)
    S = a.scratch or a.work; os.makedirs(S, exist_ok=True)   # the shader steps' small files (--scratch); setup.log, the unpacked game and the marks stay in --work
    log = open(os.path.join(a.work, 'setup.log'), 'a', buffering=1)
    py = sys.executable; env = dict(os.environ, PYTHONUNBUFFERED='1')
    env['PATH'] = a.bin + os.pathsep + env.get('PATH', '')
    tool = lambda n: os.path.join(a.bin, n)
    steps = ['unpack the game', 'rewrite the code', 'find the shaders', 'translate the shaders', 'pack the shaders', 'finish']
    def step(i, extra=''):
        print(f'STEP {i}/{len(steps)} {steps[i - 1]}{extra}', flush=True); log.write(f'== {time.strftime("%H:%M:%S")} {steps[i - 1]}{extra}\n')
    def run(cmd, retry_killed=0, **kw):
        # retry_killed: the shader translation, which Android's low-memory killer can stop as a whole (#51: both setups ended in it with no failure line): it is run
        #   again that many times, with half the translators each time; what it translated is kept in its cache, so a retry goes on where it stopped
        e = kw.pop('env', env)
        for attempt in range(retry_killed + 1):
            log.write('$ ' + ' '.join(map(str, cmd)) + '\n')
            r = subprocess.run(list(map(str, cmd)), cwd=a.bin, stdout=log, stderr=subprocess.STDOUT, env=e, **kw)
            if r.returncode >= 0 or attempt == retry_killed: break
            slots = max(1, int(e.get('DM_GATE_SLOTS', e.get('J', '8'))) // 2); e = dict(e, J=str(slots), DM_GATE_SLOTS=str(slots))
            log.write(f'{os.path.basename(str(cmd[1]))} was stopped ({r.returncode}): again with {slots} at a time\n')
        if r.returncode:
            name = os.path.basename(str(cmd[1] if str(cmd[0]) == py else cmd[0]))
            if r.returncode < 0:
                try: reason = signal.Signals(-r.returncode).name
                except ValueError: reason = f'signal {-r.returncode}'
                raise RuntimeError(f'{name} terminated by {reason} ({r.returncode}); see {log.name}')
            hint, allow = explain_failure(log.name, files) if name == 'nx_extract' else ('', False)   # (files: the chosen dump files, set before the unpacker runs)
            if allow and not a.allow_damaged: print('OFFER allow-damaged', flush=True)   # the setup screen offers "Set up anyway"
            elif allow: hint = 'even set up anyway, your files could not be read: ' + hint.split(':')[0] + '. Copy them again in full or dump them again from your Switch'
            raise RuntimeError(f'{name} failed ({r.returncode}){": " + hint if hint else ""}; see {log.name}')
    def write_translated(work, chain):   # the translation is done: a fresh setup of the same dump keeps it (translation_kept)
        import json
        json.dump({'chain': chain, 'found': found_digest(work)}, open(translated_mark(work), 'w', encoding='utf-8'))
    def reflect(vk, built):
        # the replay's reflection (a .vkr for each translated shader), read straight from the shader build's folder (built: its <key>_b.json). Copying those files
        #   (38,500 for Sword) into vk first took hours on a phone's shared storage, with nothing on the screen (#100: the setup sat after the translation was done)
        nspv = sum(f.endswith('.spv') and not f.endswith('.gl.spv') for f in os.listdir(vk))
        log.write(f'reflection for {nspv} shaders\n')
        stop5 = threading.Event(); threading.Thread(target=watch_files, args=(vk, '.vkr', max(nspv, 1), stop5), daemon=True).start()
        try: run([py, os.path.join(DM, 'android/tools/vk_meta.py'), built, vk, built])
        finally: stop5.set()
    keys = os.path.join(a.keys, 'prod.keys') if a.keys else None
    if not a.shaders_only and not a.installed and not (a.base and nup_read.is_nup(a.base)) and not (keys and os.path.isfile(keys)): raise RuntimeError(f'no prod.keys in {a.keys}')
    ex = os.path.join(a.work, 'extract')

    # --resume (the setup screen, after Android stopped this setup, #51 / #52: exit 137 during the shader translation): resume.json, written once the shader scan is done,
    #   says what steps 1-3 found; the unpacked game, the rewritten code and the scanned shaders are still in place, and the translation goes on from what it had done
    state = os.path.join(a.work, 'resume.json'); resumed = False; from_app = False
    if a.resume and os.path.isfile(state) and (a.shaders_only or os.path.isfile(os.path.join(ex, 'ExeFS', 'main'))) and os.path.isdir(os.path.join(S, 'shader_pkg')):
        import json
        st = json.load(open(state, encoding='utf-8'))
        a.out = st['out']; games = st['games']; files = st['files']
        if st.get('game'):
            PROFILE = _game.load(st['game']); NAME = PROFILE.get('name'); env['DM_GAME'] = os.environ['DM_GAME'] = st['game']
            print(f'GAME {st["game"].upper()}', flush=True)
        exefs, romfs, pkg, pat = os.path.join(ex, 'ExeFS'), os.path.join(ex, 'RomFS'), os.path.join(S, 'shader_pkg'), os.path.join(a.out, 'patched')
        if a.shaders_only: romfs = os.path.join(a.out, 'RomFS')   # (a shaders-only update reads the game's own RomFS: nothing was unpacked)
        resumed = True; log.write(f'== {time.strftime("%H:%M:%S")} resumed after a stop: steps 1-3 kept, the translation goes on\n')
    # --shaders-only: an app version whose shader translation changed needs only steps 3-6. The game set up before already holds what they read: RomFS/ (moved there
    #   at the end of that setup) and the rewritten main (patched/main.patched.bin: the decompressed image with only its code rewritten, so the shaders embedded in its
    #   data are the dump's own). No dump, no keys, nothing unpacked: the player is not asked for anything (before, every such update meant choosing the files and
    #   unpacking 12 GB again). The old pack and its ready file stay until the new one is complete
    main_src = None
    if not resumed and a.shaders_only:
        files, games = [], []
        romfs, exefs = os.path.join(a.out, 'RomFS'), os.path.join(ex, 'ExeFS')
        main_src, pkg = os.path.join(a.out, 'patched', 'main.patched.bin'), os.path.join(S, 'shader_pkg')
        pat = os.path.join(a.out, 'patched')   # (the Trinity games' shader scan runs the rewritten modules: step 3)
        if not (os.path.isdir(romfs) and os.path.isfile(main_src)):
            raise RuntimeError('this game was set up without the files a shaders-only update reads (RomFS, patched/main.patched.bin): choose your files and set it up again')
        log.write(f'== {time.strftime("%H:%M:%S")} shaders only: from {romfs} and {main_src}\n')
    elif not resumed and a.installed:
        # --installed: the game from an app that already holds it (the Legends: Arceus app built on a PC: its APKs carry assets/game/RomFS and assets/game/patched, the code
        #   rewritten by this same patch_nso.py). Steps 1 and 2 take them from there; the shaders are scanned and translated as for a dump (the old app's pack is another chain)
        import zipfile
        step(1, ' (from the installed app)')
        apks = sorted(os.path.join(a.installed, f) for f in os.listdir(a.installed) if f.endswith('.apk'))
        if not apks: raise RuntimeError(f'no APKs in {a.installed}')
        if os.path.isdir(ex): shutil.rmtree(ex)
        romfs = os.path.join(ex, 'RomFS'); exefs = os.path.join(ex, 'ExeFS'); files = apks; games = [g for g in (a.games or '').split(',') if g]; aoc = None
        zs = [zipfile.ZipFile(f) for f in apks]
        # its RomFS is in two trees: assets/game/RomFS (files kept as they are) and assets/gamez/RomFS (files that compress, in the app's block format: "NXZ1", u32 block
        #   size, u64 size, u32 block count, u32 block offsets [count + 1] from the end of the table, then the blocks: zlib, or raw when stored at their full size;
        #   that app's compat/apkfs.c, dm/android/tools/nxz_pack.py there). Most of the game's shader files (.bnsh, .ptcl) are in the second
        RP, ZP, PP = 'assets/game/RomFS/', 'assets/gamez/RomFS/', 'assets/game/patched/'
        mem = [(z, i, False) for z in zs for i in z.infolist() if i.filename.startswith(RP) and not i.is_dir()] + \
              [(z, i, True) for z in zs for i in z.infolist() if i.filename.startswith(ZP) and not i.is_dir()]
        def nxz_size(z, i):
            with z.open(i) as f: h = f.read(20)
            return struct.unpack_from('<Q', h, 8)[0] if h[:4] == b'NXZ1' else i.file_size
        need = sum(nxz_size(z, i) if c else i.file_size for z, i, c in mem) + (1 << 30); free = shutil.disk_usage(a.work).free
        log.write(f'installed app: {len(apks)} APKs, {len(mem)} RomFS files ({need >> 20} MB with room for the shaders), {free >> 20} MB free\n')
        if not mem: raise RuntimeError('the installed app holds no game files (assets/game/RomFS)')
        if free < need: raise RuntimeError(f'not enough free storage: the setup needs about {need / (1 << 30):.1f} GB free and the phone has {free / (1 << 30):.1f} GB')
        cuts = next((z.read(PP + 'main.cuts.tsv').decode() for z in zs if PP + 'main.cuts.tsv' in z.namelist()), '')
        build_id = next((l.split('\t')[1].strip() for l in cuts.splitlines() if l.startswith('# BUILD_ID')), '')
        builds = PROFILE.builds()
        if build_id not in {b.get('main') for b in builds.values()}:
            raise RuntimeError(f'the installed app holds {NAME} of another version (main {build_id or "unknown"}): this app needs update ' + ', '.join(sorted(b['display'] for b in builds.values())))
        try: os.remove(os.path.join(a.out, 'ready'))
        except FileNotFoundError: pass
        done = 0
        import zlib
        for z, i, comp in mem:
            dst = os.path.join(romfs, i.filename[len(ZP if comp else RP):]); os.makedirs(os.path.dirname(dst), exist_ok=True)
            with z.open(i) as src, open(dst, 'wb') as out:
                if not comp: shutil.copyfileobj(src, out, 1 << 22)
                else:
                    h = src.read(20)
                    if h[:4] != b'NXZ1': raise RuntimeError(f'{i.filename} is not in the block format')
                    bs, size, n = struct.unpack_from('<IQI', h, 4); offs = struct.unpack(f'<{n + 1}I', src.read(4 * (n + 1)))
                    for k in range(n):
                        blk = src.read(offs[k + 1] - offs[k]); rawn = min(bs, size - k * bs)
                        out.write(blk if len(blk) == rawn else zlib.decompress(blk))
                    if out.tell() != size: raise RuntimeError(f'{i.filename}: {out.tell()} bytes unpacked, not {size}')
            done += 1
            if done % 200 == 0: print(f'PROGRESS {done}/{len(mem)}', flush=True)
        step(2, ' (from the installed app)')
        pat = os.path.join(a.out, 'patched'); shutil.rmtree(pat, ignore_errors=True); os.makedirs(pat)
        for z in zs:
            for i in z.infolist():
                if i.filename.startswith(PP) and not i.is_dir():
                    with z.open(i) as src, open(os.path.join(pat, i.filename[len(PP):]), 'wb') as out: shutil.copyfileobj(src, out, 1 << 22)
        if not all(os.path.isfile(os.path.join(pat, m + '.patched.bin')) for m in PROFILE.words('modules')): raise RuntimeError('the installed app lacks some of the rewritten code (assets/game/patched)')
        log.write(f'from the installed app: main {build_id}, rewritten code {sorted(os.listdir(pat))[:3]}...\n')
        step(3)
        pkg = os.path.join(S, 'shader_pkg'); shutil.rmtree(pkg, ignore_errors=True)
        if PROFILE.get('shader_oodle', 'off') == 'on':
            if not os.path.isfile(tool('dmoodle')): raise RuntimeError(f'{NAME} needs the dmoodle tool, which this app build does not have')
            env.update(DM_OODLE_HOST=tool('dmoodle'), DM_OODLE_MODULES=pat, DM_OODLE_FILTER='BNSH')
        run([py, chain_tool('shader_split.py'), romfs, '-', pkg,   # ('-': no main; this game has no shaders in it)
             os.path.join(a.work, 'shader_map.found.tsv'), os.path.join(a.work, 'shader_facts.found.tsv'), os.path.join(a.work, 'shader_pairs.found.tsv')],
            env=dict(env, DM_NVN_CAPTURE=os.path.join(a.out, 'nvn_capture')))
        from_app = True   # (steps 1-3 done: on to the translation)
    elif not resumed:
        step(1)
        aoc = os.path.join(a.work, 'aoc')
        # a Switch 2 dump in one .nup file (nup_read.py): unpacked by the setup itself, no keys; the profile is the one of the program it holds (unpack_nup)
        nup = bool(a.base) and nup_read.is_nup(a.base)
        if nup: files, tid, name = unpack_nup(a, ex, aoc, log, env); exefs, romfs = os.path.join(ex, 'ExeFS'), os.path.join(ex, 'RomFS')
        else:
            if os.path.isdir(ex): shutil.rmtree(ex)
            # the DLC unpacks into the scratch folder first: which game the files are is only known once they are unpacked, and the chosen game's own DLC (another game's
            # when the files are the other one of the pair) must stay until this setup replaces it
            shutil.rmtree(aoc, ignore_errors=True)
            # every chosen file in one run: the unpacker tells base game, update and DLC apart by their contents, not their names or the order they were chosen in
            # (an update named without [UPD], a merged XCI, DLC chosen first all work)
            files = [f for f in [a.base, a.update] + a.dlc if f]
            log.write('selected files:\n')
            for f in files:
                try: log.write(f'  {f} ({os.path.getsize(f)} bytes)\n')
                except OSError as e: log.write(f'  {f} (stat failed: {e})\n')
            try:
                free = shutil.disk_usage(a.work).free
                log.write(f'free space at extraction start: {free} bytes\n')
            except OSError as e: free = None; log.write(f'free-space check failed: {e}\n')
            # the unpacked game takes about as much as the files it comes from, plus the shaders: said now, not as a failure halfway through the unpacking
            try: need = sum(os.path.getsize(f) for f in files) + (1 << 30)
            except OSError: need = 0
            if free is not None and need and free < need:
                raise RuntimeError(f'not enough free storage: the setup needs about {need / (1 << 30):.1f} GB free and the phone has {free / (1 << 30):.1f} GB. '
                                   'Free some space (or delete files you copied into the app), then set up again')
            run([tool('nx_extract'), keys, files[0], '-', ex, '--aoc-dir', aoc] + [x for f in files[1:] for x in ('--more', f)] + (['--allow-damaged'] if a.allow_damaged else []))
            exefs, romfs = os.path.join(ex, 'ExeFS'), os.path.join(ex, 'RomFS')
            if not os.path.isfile(os.path.join(exefs, 'main')): raise RuntimeError(f'the dump has no main module: is it {NAME}?')
            # another game (the other one of Sword and Shield most often, #46) said so before the version check, which would otherwise ask for an update the user already chose:
            # control.nacp holds the title's application ID at 0x3038 and its English name at 0
            try:
                nacp = open(os.path.join(ex, 'control.nacp'), 'rb').read()
                tid = struct.unpack_from('<Q', nacp, 0x3038)[0]
                name = nacp[:0x200].split(b'\0')[0].decode('utf-8', 'replace')
            except (OSError, struct.error): tid, name = 0, ''
        # --games (the app's games, its own first) and --root (the app's folder): the dump says which game it is, and it is set up in that game's place: the first game in
        # --root, another in --root/<title ID>, replacing what was there (one of each game). Without --games, the profile's game only
        games = [g for g in (a.games or '').split(',') if g]
        if tid and games:
            hit = next((i for i, g in enumerate(games) if int(g, 16) == tid), None)
            if hit is None:
                have = ' and '.join(_game.load(g).get('name') for g in games)
                raise RuntimeError(f'your files are {name or "another game"} ({tid:016X}): this app runs {have}')
            PROFILE = _game.load(games[hit]); NAME = PROFILE.get('name'); env['DM_GAME'] = os.environ['DM_GAME'] = games[hit]
            out = a.root if hit == 0 else os.path.join(a.root, games[hit].upper())
            if os.path.realpath(out) != os.path.realpath(a.out):
                os.makedirs(out, exist_ok=True); a.out = out
            log.write(f'the dump is {NAME} ({tid:016X}): set up in {a.out}\n'); print(f'GAME {games[hit].upper()}', flush=True)
        elif tid and tid != PROFILE.title_id:
            other = _game.by_title(tid)
            name = (other.get('name') if other else name) or 'another game'
            raise RuntimeError(f'your files are {name} ({tid:016X}), not {NAME} ({PROFILE.title_id:016X})')
        # the game's version, checked now rather than as a failure ten minutes later in the shader steps: the code (main's build ID) must be one the profile knows
        with open(os.path.join(exefs, 'main'), 'rb') as f: build_id = f.read(0x50)[0x40:0x50].hex()
        builds = PROFILE.builds(); want = ', '.join(sorted(b['display'] for b in builds.values()))
        log.write(f'main build ID {build_id}\n')   # (with the unpacker's "N updates in the files" line: which update's code was taken)
        if build_id not in {b.get('main') for b in builds.values()}:
            have = ''
            try: have = open(os.path.join(ex, 'control.nacp'), 'rb').read()[0x3060:0x3070].split(b'\0')[0].decode()
            except OSError: pass
            raise RuntimeError(f'your files hold {NAME} {have or "of an unknown version"}, and this app needs update {want}: '
                               f'choose the {want} update too (a separate update file, or a dump that includes it)')

        # from here the game's folder changes: it is not ready until this setup finishes (a setup stopped halfway left the old ready file, and Play then started a game
        # with its rewritten code deleted)
        try: os.remove(os.path.join(a.out, 'ready'))
        except FileNotFoundError: pass
        dst = os.path.join(a.out, 'aoc'); shutil.rmtree(dst, ignore_errors=True)
        if os.path.isdir(aoc): shutil.move(aoc, dst)
        aoc = dst
        # the game's icon (home screen shortcut, launcher card, recent apps) written now, not only at the very end: a setup that stops or fails later keeps it
        if os.path.isfile(os.path.join(ex, 'icon.jpg')): shutil.copyfile(os.path.join(ex, 'icon.jpg'), os.path.join(a.out, 'icon.jpg'))

        step(2)
        pat = os.path.join(a.out, 'patched'); shutil.rmtree(pat, ignore_errors=True); os.makedirs(pat)
        for m in PROFILE.words('modules'):
            if os.path.isfile(os.path.join(exefs, m)):
                run([py, os.path.join(DM, 'tools/patch_nso.py'), os.path.join(exefs, m), pat, m], env=dict(env, DM_PATCH_TARGET='android'))

    # setup_until code (a bring-up profile: Pokémon Scarlet's Switch 2 program before its shader translator is in): the game is unpacked and its code
    #   rewritten, the shader steps are left out and the game is marked ready with no shader pack, so its boot can be tried; the engine draws nothing it has no shader for
    code_only = PROFILE.get('setup_until', '') == 'code'
    if code_only:
        for t in ('shader_map.found.tsv', 'shader_facts.found.tsv', 'shader_pairs.found.tsv'): open(os.path.join(a.work, t), 'w').close()
        chain = 'none'; print('STEP 3/6 shaders left out (setup_until code)', flush=True); log.write('shaders: left out (setup_until code)\n')
    else:
        if not resumed:
            step(3)
            pkg = os.path.join(S, 'shader_pkg'); shutil.rmtree(pkg, ignore_errors=True)
            # the shaders an earlier run of the game captured (nvn_capture/ in the game dir, android_main.c DM_NVN_CAPTURE) go into the new pack too: the game saves each
            # one only once, so a pack rebuilt without them would never get them back
            # Trinity games (Violet: every file of arc/data.trpfs is Oodle-compressed): the scan decodes them with the game's own decoder, dmoodle running the rewritten
            # modules of step 2, and only the files that hold shaders come back over the pipe (hle_oodle.c DM_OODLE_SERVE=BNSH)
            if PROFILE.get('shader_oodle', 'off') == 'on':
                if not os.path.isfile(tool('dmoodle')): raise RuntimeError(f'{NAME} needs the dmoodle tool, which this app build does not have')
                env.update(DM_OODLE_HOST=tool('dmoodle'), DM_OODLE_MODULES=pat, DM_OODLE_FILTER='BNSH')
            run([py, chain_tool('shader_split.py'), romfs, main_src or os.path.join(exefs, 'main'), pkg,
                 os.path.join(a.work, 'shader_map.found.tsv'), os.path.join(a.work, 'shader_facts.found.tsv'), os.path.join(a.work, 'shader_pairs.found.tsv')],
                env=dict(env, DM_NVN_CAPTURE=os.path.join(a.out, 'nvn_capture')))

            import json
            json.dump({'out': a.out, 'game': env.get('DM_GAME'), 'games': games, 'files': files}, open(state, 'w', encoding='utf-8'))
        step(4)
        chain = subprocess.run([py, chain_tool('dmsh_chain.py')], capture_output=True, text=True, env=env).stdout.strip()
        # The other game of the pair already set up with the same translation chain (Scarlet and Violet share every one of their 35,937 shaders; Sword and Shield most of
        # theirs): its pack is linked (or copied) in, and only the shaders it lacks are translated and merged into it, instead of the hours of translating them all
        found_keys = {bytes.fromhex(c[3][:16]) for c in (l.rstrip('\n').split('\t') for l in open(os.path.join(a.work, 'shader_map.found.tsv'), encoding='utf-8'))
                      if len(c) > 3 and len(c[3]) >= 16 and not c[0].startswith('#') and c[0] != 'package'}
        donor = None
        for i, g in enumerate(games):
            d = a.root if i == 0 else os.path.join(a.root, g.upper())
            dp = os.path.join(d, 'shaders.pak')
            if os.path.realpath(d) == os.path.realpath(a.out) or not os.path.isfile(dp) or not os.path.isfile(os.path.join(d, 'ready')): continue
            try: have, pchain = pak_keys(dp)
            except (OSError, RuntimeError, struct.error): continue
            if pchain == chain and len(found_keys & have) > len(found_keys) // 2: donor = (dp, have); break
        if donor:
            dp, have = donor; missing = sorted(k.hex() for k in found_keys - have)
            log.write(f'shaders: {len(found_keys) - len(missing)} of {len(found_keys)} taken from {dp}, {len(missing)} to translate\n')
            print(f'STEP 4/6 translate the shaders (reusing {len(found_keys) - len(missing)} from your other game)', flush=True)
            target = os.path.join(a.out, 'shaders.pak'); tmp = target + '.part'
            for f in (tmp, target):
                if os.path.exists(f): os.remove(f)
            try: os.link(dp, tmp)   # (no extra space: a later merge into either game writes a new file and leaves the other's alone)
            except OSError:   # (a link made but reported failed would make the copy below 'the same file': #320)
                if os.path.lexists(tmp): os.remove(tmp)
                shutil.copyfile(dp, tmp)
            if missing:
                vk = os.path.join(S, 'vk', 'b-' + chain); cache = os.path.join(S, 'shader_cache')
                kept = not resumed and translation_kept(a.work, chain)
                if kept: log.write('the shaders the last setup of this dump translated are kept: only what is missing is translated\n')
                if not resumed and not kept: shutil.rmtree(os.path.dirname(vk), ignore_errors=True); shutil.rmtree(cache, ignore_errors=True)
                os.makedirs(vk, exist_ok=True)
                gate = os.path.isfile(tool('dmsh_gate')) and os.path.isfile('/proc/meminfo')
                xenv = dict(XLATE=tool('dmsh_gate'), DM_GATE_EXEC=xlate_tool(a), DM_GATE_SLOTS=env.get('J', '8'), DM_GATE_DIR=S) if gate else dict(XLATE=xlate_tool(a))
                run([py, chain_tool('dmsh_build.py'), pkg, cache, *missing], retry_killed=3,
                    env=dict(env, DMSH_SPV_ONLY='1', VK_SPV_OUT=vk, **xenv, DMSH_CAS=os.path.join(S, 'cas'), WORK=S,
                             DMSH_SOURCE_MAP=os.path.join(a.work, 'shader_map.found.tsv'), DMSH_FACTS=os.path.join(a.work, 'shader_facts.found.tsv'),
                             DMSH_PAIRS=os.path.join(a.work, 'shader_pairs.found.tsv'), MAIN=os.path.join(exefs, 'main')))
                built = os.path.join(cache, 'b-' + chain)
                write_translated(a.work, chain)
                step(5)
                reflect(vk, built)
                small = os.path.join(S, 'shaders.new.pak'); run([py, os.path.join(DM, 'android/tools/spv_pak.py'), vk, small])
                pak_merge(tmp, small); os.remove(small)
            else: step(5)
            os.replace(tmp, target)
        else:
            vk = os.path.join(S, 'vk', 'b-' + chain); cache = os.path.join(S, 'shader_cache')
            kept = not resumed and translation_kept(a.work, chain)
            if kept: log.write('the shaders the last setup of this dump translated are kept: only what is missing is translated\n')
            if not resumed and not kept:
                shutil.rmtree(os.path.dirname(vk), ignore_errors=True); shutil.rmtree(cache, ignore_errors=True)
            if not resumed:
                for d in glob.glob(os.path.join(S, 'dmsh_*')): shutil.rmtree(d, ignore_errors=True)   # an interrupted run's scratch dir would count toward the progress
            os.makedirs(vk, exist_ok=True)
            stop = threading.Event(); found = os.path.join(a.work, 'shader_map.found.tsv'); same = {}
            # each distinct program translated once (distinct_shaders), with DM_SETUP_DEDUP=1 only: OFF by default. It gives the same pack, but a full PC setup of Shield
            #   (22 translators, 2026-11-22) took 75 min with it against 7 min without, twice in either order; why the shader build is that much slower on the shorter
            #   map is not known yet. Every shader is translated for itself, as before, until that is found
            if os.environ.get('DM_SETUP_DEDUP', '0') == '1':
                uniq = os.path.join(a.work, 'shader_map.distinct.tsv')
                try:
                    over = PROFILE.table('msl_override')
                    same = distinct_shaders(found, pkg, [str(PROFILE.table('shader_facts.tsv')), os.path.join(a.work, 'shader_facts.found.tsv')],
                                            {f.name[:-len('_b.metal')] for f in over.glob('*_b.metal')} if over.is_dir() else set(), uniq)
                except (OSError, ValueError) as e: log.write(f'shaders: the repeats could not be found ({e}): every shader is translated\n'); same = {}
                if same: log.write(f'shaders: {len(same)} are repeats of another one, {len(found_keys) - len(same)} to translate\n'); log.flush(); found = uniq
            threading.Thread(target=watch_translation, args=(found, S, os.path.join(cache, 'b-' + chain), stop), daemon=True).start()
            # the translators go through dmsh_gate when the app has it: each beyond the first starts only while the phone has the memory for it (dmsh_gate.c)
            gate = os.path.isfile(tool('dmsh_gate')) and os.path.isfile('/proc/meminfo')
            xenv = dict(XLATE=tool('dmsh_gate'), DM_GATE_EXEC=xlate_tool(a), DM_GATE_SLOTS=env.get('J', '8'), DM_GATE_DIR=S) if gate else dict(XLATE=xlate_tool(a))
            log.write(f'translators: {env.get("J", "8")} at most, ' + ('started as memory allows (dmsh_gate)\n' if gate else 'all at once (no dmsh_gate)\n'))
            try: run([py, chain_tool('dmsh_build.py'), pkg, cache], retry_killed=3,
                env=dict(env, DMSH_SPV_ONLY='1', VK_SPV_OUT=vk, **xenv, DMSH_CAS=os.path.join(S, 'cas'), WORK=S,
                         DMSH_SOURCE_MAP=found,
                         DMSH_FACTS=os.path.join(a.work, 'shader_facts.found.tsv'),
                         DMSH_PAIRS=os.path.join(a.work, 'shader_pairs.found.tsv'),
                         MAIN=os.path.join(exefs, 'main')))
            finally: stop.set()
            built = os.path.join(cache, 'b-' + chain)
            # No shader came out (every one failed in the shader build, e.g. spirv-cross could not be started): the setup stops here. It used to go on, write a pack
            #   of 0 shaders over the player's working one and mark the game ready (seen on the Android emulator, 2026-11-21)
            if not any(f.endswith('.spv') and not f.endswith('.gl.spv') for f in os.listdir(vk)):
                raise RuntimeError(f'the shader translation produced no shaders (its last lines are in {log.name}); the shader pack was left as it was')
            write_translated(a.work, chain)

            step(5)
            reflect(vk, built)
            if same: log.write(f'shaders: {share_translated(vk, same)} repeats take their translated shader\'s files\n'); log.flush()
            # the pack compressed (zlib per shader, the engine inflates each as it loads it: nvn_vk.c pak_blob): about 3.4 times smaller on the phone (Violet 2.9 GB → 0.85 GB, Sword 2.3 → 0.7)
            raw = os.path.join(S, 'shaders.raw.pak')
            run([py, os.path.join(DM, 'android/tools/spv_pak.py'), vk, raw])
            part = os.path.join(a.out, 'shaders.pak.part')   # written beside it, then swapped in: a setup stopped while writing leaves the old pack whole
            run([py, os.path.join(DM, 'android/tools/spv_pak.py'), '--compress', raw, part]); os.replace(part, os.path.join(a.out, 'shaders.pak'))
            os.remove(raw)

    step(6)
    write_runtime_shader_map(os.path.join(a.work, 'shader_map.found.tsv'),
                             str(PROFILE.table('shader_map.tsv')),
                             os.path.join(a.out, 'shader_map.tsv'))
    font = os.path.join(a.out, 'font'); os.makedirs(font, exist_ok=True)
    std = a.std_font or next((f for f in ('/system/fonts/Roboto-Regular.ttf', '/system/fonts/NotoSans-Regular.ttf') if os.path.isfile(f)), None)
    if std: shutil.copyfile(std, os.path.join(font, 'standard.ttf'))
    if a.ext_font: shutil.copyfile(a.ext_font, os.path.join(font, 'nintendo_ext.ttf'))
    if os.path.isfile(os.path.join(ex, 'icon.jpg')): shutil.copyfile(os.path.join(ex, 'icon.jpg'), os.path.join(a.out, 'icon.jpg'))   # the game's icon from the player's dump: the setup screen puts it on the home screen shortcut
    rom = os.path.join(a.out, 'RomFS')
    if os.path.realpath(rom) != os.path.realpath(romfs):
        shutil.rmtree(rom, ignore_errors=True); os.replace(romfs, rom)   # same storage: a rename, nothing copied
    for d in ('shader_pkg', 'cas', 'vk', 'shader_cache', 'extract', 'aoc'): shutil.rmtree(os.path.join(a.work, d), ignore_errors=True)   # only setup.log stays
    if S != a.work: shutil.rmtree(S, ignore_errors=True)
    try: os.remove(translated_mark(a.work))   # (its translation went with shader_cache)
    except FileNotFoundError: pass
    # the new pack holds every capture there is, so the launcher's list of captures already added is stale: the next start checks them against the pack again
    try: os.remove(os.path.join(a.out, 'captures_done'))
    except FileNotFoundError: pass
    if a.hires_romfs:   # (Legends: Z-A: the Switch 2 Edition's textures; a failure leaves the game as the Switch 1 RomFS has it)
        try: hires(a, log=log)
        except Exception as e: log.write(f'higher-resolution textures: {e}\n')
    if PROFILE.get('flat_normals', ''):   # (Legends: Arceus: No reflections, from the packs just set up; a failure leaves the game playable as the game draws it)
        try: flat_normals(a, log)
        except Exception as e: log.write(f'flat normals: {e}\n')
    try: tex_prefill(a, log, lambda: step(6, ' (textures)'))   # (a GPU without BC: the textures converted once; a failure leaves them to be converted as they load)
    except Exception as e: log.write(f'textures: {e}\n')
    # a new shaders.pak holds none of the mods' shaders (and Scarlet / Violet / Z-A's RomFS/arc/data.trpfd may be new, under an old mods/.trinity_index): the mods'
    #   step runs again at the next start (SetupActivity modShaderState compares its fingerprint with this file)
    try: os.remove(os.path.join(a.out, 'mod_shaders_done'))
    except FileNotFoundError: pass
    open(os.path.join(a.out, 'ready'), 'w').write(chain + '\n')
    try: os.remove(state)
    except FileNotFoundError: pass
    print('DONE', flush=True)

def child_dir(d, name):
    """d's sub-folder called name in any case (exefs, ExeFS, EXEFS), or None"""
    try:
        for e in sorted(os.scandir(d), key=lambda e: e.name):
            if e.is_dir() and e.name.lower() == name.lower(): return e.path
    except OSError: pass
    return None

def resolve_romfs(path):
    """The RomFS folder: path itself, or its romfs sub-folder (the dump's parent folder)"""
    if not path or not os.path.isdir(path): raise RuntimeError(f'the RomFS folder {path or ""} was not found: choose your files again')
    sub = child_dir(path, 'romfs')
    if sub: path = sub
    if os.path.isfile(os.path.join(path, 'main')): raise RuntimeError(f'{path} is an ExeFS folder, not a RomFS folder: choose the RomFS folder too')
    try: empty = not any(True for _ in os.scandir(path))
    except OSError as e: raise RuntimeError(f'the RomFS folder {path} cannot be read ({e})')
    if empty: raise RuntimeError(f'the RomFS folder {path} is empty')
    return path

def hires(a, undo=False, log=None):
    """The profile's higher-resolution textures (hires_s2.txt, dm/tools/za_hires.py) into <out>/RomFS from another edition's RomFS (--hires-romfs), or out again
    (undo). The archive is written again with the rebuilt packs in their places (Z-A: 3,343 textures, +0.6 GB; its size free once more while it runs); nothing is decoded. A Trinity mod index (<out>/mods/.trinity_index) holds a copy
    of data.trpfd: its pack sizes are brought up to date (the list of file hashes, with the mods' moved ones, is kept)"""
    own = log is None
    if own: log = open(os.path.join(a.work, 'setup.log'), 'a', buffering=1)
    lst = PROFILE.table('hires_s2.txt')
    if not undo and not lst.is_file(): raise RuntimeError(f'{NAME} has no higher-resolution textures to add')
    rom = os.path.join(a.out, 'RomFS'); fdp = os.path.join(rom, 'arc', 'data.trpfd')
    if not os.path.isfile(fdp): raise RuntimeError('the game is not set up yet (no RomFS/arc/data.trpfd)')
    tool = os.path.join(DM, 'tools', 'za_hires.py')
    if undo: cmd = [sys.executable, tool, 'undo', rom]
    else:
        src = a.hires_romfs
        if src and nup_read.is_nup(src): pass   # (the Switch 2 Edition's .nup: za_hires.py reads its archive in place, stored raw)
        elif src and not src.endswith('.trpfs'):
            src = resolve_romfs(src)
            if not os.path.isfile(os.path.join(src, 'arc', 'data.trpfs')): raise RuntimeError(f'{src} has no arc/data.trpfs: choose the Switch 2 Edition\'s RomFS folder')
        if os.path.isdir(os.path.join(rom, 'arc', '.hires_s2_undo')): log.write('higher-resolution textures: already in\n'); return
        cmd = [sys.executable, tool, 'apply', rom, src, str(lst)]
    log.write('higher-resolution textures: ' + ' '.join(cmd[2:]) + '\n')
    r = subprocess.run(cmd, stdout=log, stderr=log, env=dict(os.environ, DM_GAME=GAME))
    if r.returncode: raise RuntimeError(f'za_hires.py failed ({r.returncode}); see {log.name}')
    idx = os.path.join(a.out, 'mods', '.trinity_index', 'romfs', 'arc', 'data.trpfd')
    if os.path.isfile(idx):
        sys.path.insert(0, os.path.join(DM, 'gfx/tools')); import shader_split as ss
        fd = bytearray(open(fdp, 'rb').read()); old = open(idx, 'rb').read()
        st, n = ss.fb_vec(fd, ss.fb_root(fd), 0); st2, n2 = ss.fb_vec(old, ss.fb_root(old), 0)
        if len(old) == len(fd) and st == st2 and n == n2:
            fd[st:st + 8 * n] = old[st:st + 8 * n]; open(idx + '.new', 'wb').write(fd); os.replace(idx + '.new', idx); log.write('higher-resolution textures: mod index updated\n')
        else: os.remove(idx); log.write('higher-resolution textures: the mod index did not match the game\'s; removed (made again when mods change)\n')
    try: os.remove(os.path.join(a.out, 'texcache', 'prefill.done'))   # (other textures now: the setup's pack for a GPU without BC is made again at the next start)
    except FileNotFoundError: pass
    print('DONE', flush=True) if own else None

TEX_PREFILL_VERSION = '4'   # (2: Scarlet / Violet without the top levels of 1024 and up; 3: arrays, cube maps and BNTX past a file's start; 4: a 12 GB cap with room; keep SetupActivity.TEX_PREFILL_VERSION the same)   # (prefill.done holds it: a new one converts again at the next start, SetupActivity)
def tex_prefill(a, log=None, announce=None):
    """The game's BC textures converted once for a GPU without BC (Mali, Xclipse) into <out>/texcache/prefill.pak (gfx/tex/tex_prefill.c), which the engine's texture
    cache reads first (tex_cache.c): without it each texture is converted as the game first loads it, which stopped the picture for seconds on a Mali-G57. The tool
    asks the phone's Vulkan driver first and does nothing where it has BC, or where the engine decodes them (PowerVR, the Mali-G615 on an older driver: the engine's
    own rule, vk_quirks.h). The player's Texture format (DM_VK_BC_TRANSCODE) counts as it does in the game: on converts there too, off nowhere. With a driver package chosen the
    engine's own word for that one counts (gpu_textures.txt), as the tool can only ask the phone's own driver.
    The whole set where storage allows (Sword / Shield: 5.6 GB), else without the top level
    of textures 1024 or more on a side (4.0 GB; the mid and low tiers never load it), at most what leaves 3 GB free. <out>/texcache/prefill.done: tried (its result)"""
    own = log is None
    if own: os.makedirs(a.work, exist_ok=True); log = open(os.path.join(a.work, 'setup.log'), 'a', buffering=1)
    tool = os.path.join(a.bin, 'tex_prefill'); cache = os.path.join(a.out, 'texcache'); os.makedirs(cache, exist_ok=True)
    done = lambda what: open(os.path.join(cache, 'prefill.done'), 'w').write(f'{TEX_PREFILL_VERSION} {what}\n')
    if not os.path.isfile(tool): log.write('textures: no tex_prefill in this app build\n'); done('notool'); return   # (a marker each way: SetupActivity runs this step until there is one)
    pak = os.path.join(cache, 'prefill.pak'); env = dict(os.environ, PYTHONUNBUFFERED='1'); drv = ''
    try:   # (the game's env.txt as the game will take it: the player's Texture format, and the engine's test switches, DM_VK_NO_BC=1 / DM_NR_NO_BC: converted as for a GPU without BC on any GPU)
        for l in open(os.path.join(a.out, 'env.txt')):
            k, _, v = l.strip().partition('=')
            if k in ('DM_VK_BC_TRANSCODE', 'DM_VK_NO_BC', 'DM_NR_NO_BC') and v: env[k] = v
            if k == 'DM_VK_DRIVER': drv = v
    except OSError: pass
    if env.get('DM_VK_BC_TRANSCODE') == 'off':   # (the player's Full decode: nothing would be read now; a pack from before stays for when it is switched back, and no marker: that start asks again)
        log.write('textures: not converted, Full decode is chosen (DM_VK_BC_TRANSCODE=off)\n'); return
    try: said = open(os.path.join(a.out, 'gpu_textures.txt')).readline().split()   # (TexPrefill.java known: the engine's word, when it is for the kind of driver chosen now)
    except OSError: said = []
    said = said[0] if len(said) > 1 and said[1] == ('package' if drv else 'stock') else ''
    if drv and said == 'compact' and not env.get('DM_VK_BC_TRANSCODE'):   # (a Mali-G615 on Arm's driver before r49 with PanVK: that one reads the pack, the phone's own driver would not)
        env['DM_VK_BC_TRANSCODE'] = 'on'; log.write('textures: converted for the driver package, the engine reads them with it\n')
    try: os.remove(pak)   # (an older pack: its room counts as free, and where it is not read now it does not stay)
    except FileNotFoundError: pass
    free = shutil.disk_usage(cache).free >> 20
    if free < 4096: log.write(f'textures: {free} MB free, not enough to keep them converted\n'); done('space'); return
    trinity = os.path.isfile(os.path.join(a.out, 'RomFS', 'arc', 'data.trpfs'))   # (Scarlet / Violet / Z-A's one archive; Legends: Arceus has Oodle too, but in .gfpak packs)
    # (Scarlet / Violet's whole set is about twice the 8 GB cap: a phone without BC, Mali or Xclipse, is mid or low tier and never loads the top level of a texture
    #   1024 or more on a side (DM_NR_TEX_LOD, quality_tier.h), so that level is left to be converted when a top-tier phone loads it, and kept on disk then)
    # the cap: 12 GB where 32 GB or more are free (Scarlet's set with its arrays came to more than 8 GB on a phone), else 8 GB leaving 3 GB free; DM_TEX_PREFILL_MB in
    #   the game's env.txt sets it. What does not fit is converted when the game first loads it, as before, and kept on disk
    cap = min(12288, free - 8192) if free >= 32768 else min(8192, free - 3072)
    try:
        for l in open(os.path.join(a.out, 'env.txt')):
            k, _, v = l.strip().partition('=')
            if k == 'DM_TEX_PREFILL_MB' and v.isdigit() and int(v) >= 256: cap = min(int(v), free - 3072)
    except OSError: pass
    opts = ['--max-mb', str(cap)] + (['--top-skip', '1024'] if free < 12288 or trinity else [])
    if trinity:   # (Trinity: Scarlet / Violet / Z-A's packs are Oodle-compressed; the game's own decoder unpacks them for the tool)
        dmo = os.path.join(a.bin, 'dmoodle')
        if not os.path.isfile(dmo): log.write('textures: no dmoodle in this app build\n'); done('notool'); return
        cmd = [sys.executable, os.path.join(DM, 'android/tools/tex_prefill_trinity.py'), '--romfs', os.path.join(a.out, 'RomFS'), '--tool', tool, '--oodle', dmo,
               '--modules', os.path.join(a.out, 'patched'), '--out', pak, '--'] + opts
    else: cmd = [tool, '--romfs', os.path.join(a.out, 'RomFS'), '--out', pak, '--gpu-check'] + opts
    if announce: announce()
    elif own: print('STEP 1/1 converting the textures for this phone', flush=True)
    log.write('$ ' + ' '.join(cmd) + '\n')
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=env)
    for line in p.stdout:
        if line.startswith('PROGRESS '): print(line.strip(), flush=True)
        else: log.write('textures: ' + line)
    rc = p.wait()
    if rc == 4: done('bc')   # (this GPU samples BC itself)
    elif rc == 6: done('left' if said == 'compact' else 'decode')   # (the engine decodes them on this GPU: SetupActivity asks again only when that changes, TexPrefill.java. "left": it says it
        #   converts, the tool says it does not: not asked again, before 12-31 this step ran at every start then)
    elif rc: log.write(f'textures: tex_prefill failed ({rc})\n'); done(f'failed {rc}')
    else: done('ok')
    if own: print('DONE', flush=True)

def flat_normals(a, log=None):
    """The profile's flat normal maps (flat_normals: the RomFS folder of the packs, flat_normals_names: the textures) into <out>/flat_normals, from the game's own packs in
    <out>/RomFS, decoded with the game's own Oodle decoder (dmoodle and the rewritten modules of this setup). The engine lays the folder over the RomFS while the
    setting is on (android_main.c flat_normals). <out>/flat_normals/done holds the profile's names, so a changed list makes them again (SetupActivity)"""
    folder, names = PROFILE.get('flat_normals', ''), PROFILE.get('flat_normals_names', '')
    if not folder: return
    own = log is None
    if own: os.makedirs(a.work, exist_ok=True); log = open(os.path.join(a.work, 'setup.log'), 'a', buffering=1)
    dst = os.path.join(a.out, 'flat_normals'); dmo = os.path.join(a.bin, 'dmoodle')
    if not os.path.isfile(dmo): raise RuntimeError(f'{NAME} needs the dmoodle tool for its flat normal maps, which this app build does not have')
    if own: print('STEP 1/1 flat normal maps', flush=True)
    cmd = [sys.executable, os.path.join(DM, 'android/tools/flat_normals.py'), '--romfs', os.path.join(a.out, 'RomFS'), '--out', dst, '--folder', folder, '--names', names,
           '--oodle', dmo, '--modules', os.path.join(a.out, 'patched')]
    log.write('$ ' + ' '.join(cmd) + '\n')
    r = subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT, env=dict(os.environ, PYTHONUNBUFFERED='1'))
    if r.returncode: raise RuntimeError(f'flat_normals.py failed ({r.returncode}); see {log.name}')
    open(os.path.join(dst, 'done'), 'w').write(names + '\n')
    if own: print('DONE', flush=True)

def pak_keys(path):   # the keys an NXSP shader pack holds, and its chain version
    with open(path, 'rb') as f:
        h = f.read(28)
        if h[:4] != b'NXSP': raise RuntimeError(f'{path} is not a shader pack')
        ver, n = struct.unpack_from('<II', h, 4)
        if ver not in (1, 2, 3, 4): raise RuntimeError(f'{path} has unsupported shader pack version {ver}')
        stride = 44 if ver >= 3 else 32; idx = f.read(stride * n)
    if len(idx) != stride * n: raise RuntimeError(f'{path} has a truncated shader pack index')
    return {idx[stride * i:stride * i + 8] for i in range(n)}, h[12:28].rstrip(b'\0').decode()

def pak_merge(path, add):   # merge a new uncompressed shader pack into the existing pack, preserving any GL depth variants
    with open(add, 'rb') as f: b = f.read()
    add_ver, nb = struct.unpack_from('<II', b, 4)
    if b[:4] != b'NXSP' or add_ver not in (1, 3): raise RuntimeError(f'{add} is not an uncompressed shader pack')
    add_stride = 44 if add_ver == 3 else 32
    src = open(path, 'rb'); h = src.read(28); ver, na = struct.unpack_from('<II', h, 4)
    if h[:4] != b'NXSP' or ver not in (1, 2, 3, 4): raise RuntimeError(f'{path} has an unsupported shader pack')
    old_stride = 44 if ver >= 3 else 32; compressed = ver in (2, 4)
    old_index = src.read(old_stride * na)
    has_gl = ver >= 3 or add_ver >= 3; new_stride = 44 if has_gl else 32; new_ver = (4 if compressed else 3) if has_gl else (2 if compressed else 1)
    index_delta = (new_stride - old_stride) * na + new_stride * nb
    end = os.fstat(src.fileno()).st_size + index_delta; rows = []; blobs = []
    for i in range(na):
        e = old_index[old_stride * i:old_stride * (i + 1)]
        so, sl, ro, rl = struct.unpack_from('<QIQI', e, 8)
        row = [e[:8], so + index_delta, sl, ro + index_delta, rl]
        if has_gl:
            go, gl = struct.unpack_from('<QI', e, 32) if old_stride == 44 else (0, 0)
            row += [go + index_delta if gl else 0, gl]
        rows.append(tuple(row))
    for i in range(nb):
        e = b[28 + add_stride * i:28 + add_stride * (i + 1)]
        so, sl, ro, rl = struct.unpack_from('<QIQI', e, 8); row = [e[:8]]
        pairs = [(so, sl), (ro, rl)]
        if add_stride == 44: pairs.append(struct.unpack_from('<QI', e, 32))
        elif has_gl: pairs.append((0, 0))
        for o, l in pairs:
            if not l: row += [0, 0]; continue
            blob = b[o:o + l]
            if len(blob) != l: raise RuntimeError(f'{add} has a truncated shader blob')
            if compressed: blob = struct.pack('<I', l) + zlib.compress(blob, 9)
            row += [end, len(blob)]; blobs.append(blob); end += len(blob)
        rows.append(tuple(row))
    rows.sort(key=lambda r: r[0]); tmp = path + '.new'
    with open(tmp, 'wb') as out:
        out.write(h[:4] + struct.pack('<II', new_ver, na + nb) + h[12:28])
        for row in rows:
            out.write(row[0] + (struct.pack('<QIQIQI', *row[1:]) if has_gl else struct.pack('<QIQI', *row[1:])))
        src.seek(28 + old_stride * na)
        while True:
            chunk = src.read(1 << 24)
            if not chunk: break
            out.write(chunk)
        for blob in blobs: out.write(blob)
    src.close(); os.replace(tmp, path)

def trinity_index(a, roots, log):
    # Trinity games (Scarlet / Violet) read every file through arc/data.trpfd, the sorted list of its paths' FNV-1a 64 hashes: a mod's loose file is only read once its path
    #   is out of that list. <game>/mods/.trinity_index/romfs/arc/data.trpfd is the game's own index with every path the enabled mods replace moved up by one (the list stays
    #   sorted, every other file is still found); android_main.c lays it over the RomFS first. No mods: it goes, so no path is left pointing at a loose file that is gone
    src = os.path.join(a.out, 'RomFS', 'arc', 'data.trpfd'); idx = os.path.join(a.out, 'mods', '.trinity_index')
    if not os.path.isfile(src): return
    sys.path.insert(0, os.path.dirname(chain_tool('shader_split.py'))); import shader_split as ss, bisect
    def fnv(s):
        h = 0xcbf29ce484222645
        for c in s.encode(): h = ((h ^ c) * 0x100000001b3) & 0xffffffffffffffff
        return h
    rels = set()
    for r in roots:
        for d, _, fs in os.walk(r):
            for f in fs:
                rel = os.path.relpath(os.path.join(d, f), r).replace(os.sep, '/')
                if rel != 'arc/data.trpfd': rels.add(rel)
    shutil.rmtree(idx, ignore_errors=True)
    if not rels: log.write('trinity index: no mod files, none\n'); return
    fd = bytearray(open(src, 'rb').read()); fr = ss.fb_root(fd); st, n = ss.fb_vec(fd, fr, 0)
    hashes = list(struct.unpack_from(f'<{n}Q', fd, st)); moved = 0
    for rel in sorted(rels):
        h = fnv(rel); i = bisect.bisect_left(hashes, h)
        if i < n and hashes[i] == h and (i + 1 >= n or hashes[i + 1] != h + 1):
            struct.pack_into('<Q', fd, st + 8 * i, h + 1); moved += 1
    os.makedirs(os.path.join(idx, 'romfs', 'arc')); open(os.path.join(idx, 'romfs', 'arc', 'data.trpfd'), 'wb').write(fd)
    # the mods it was made for, one a line ("." = mods/romfs itself): android_main.c mods_romfs uses the index only while the same mods load
    mods = os.path.realpath(os.path.join(a.out, 'mods'))
    open(os.path.join(idx, 'roots.txt'), 'w').write(''.join(('.' if os.path.realpath(os.path.dirname(r)) == mods else os.path.basename(os.path.dirname(r))) + '\n' for r in roots))
    log.write(f'trinity index: {moved} of {len(rels)} mod file(s) taken out of the pack (the rest are new files)\n')

def mod_plugins(a):
    # Mods with a code plugin (exefs/subsdk0..9, exlaunch: Compass for Scarlet / Violet): rewritten like the game's own modules (patch_nso.py, Android target) into
    #   <mod>/exefs/.dm, then <name>.src written last with the source's size and time (ms): android_main.c loads a plugin only while that still matches. One that fails
    #   is said and left out; the others still go
    log = open(os.path.join(a.work, 'setup.log'), 'a', buffering=1); py = sys.executable
    env = dict(os.environ, PYTHONUNBUFFERED='1', DM_PATCH_TARGET='android')
    log.write(f'== {time.strftime("%H:%M:%S")} mod code plugins in {a.mod_plugins}\n')
    todo, failed = [], []
    for nm in sorted(os.listdir(a.mod_plugins)) if os.path.isdir(a.mod_plugins) else []:
        ex = os.path.join(a.mod_plugins, nm, 'exefs')
        if nm.startswith(('.', '-')) or nm == 'romfs' or not os.path.isdir(ex): continue
        for k in range(10):
            src = os.path.join(ex, f'subsdk{k}')
            if not os.path.isfile(src): continue
            st = os.stat(src); stamp = f'{st.st_size} {st.st_mtime_ns // 1000000}'; out = os.path.join(ex, '.dm')
            try: have = open(os.path.join(out, f'subsdk{k}.src')).read().strip()
            except OSError: have = ''
            if have != stamp or not os.path.isfile(os.path.join(out, f'subsdk{k}.patched.bin')): todo.append((nm, k, src, out, stamp))
    print(f'STEP 1/1 prepare {len(todo)} mod code plugin(s)', flush=True)
    for i, (nm, k, src, out, stamp) in enumerate(todo):
        tmp = out + '.tmp'; shutil.rmtree(tmp, ignore_errors=True); os.makedirs(tmp)
        log.write(f'$ patch_nso.py {src} subsdk{k}\n')
        r = subprocess.run([py, os.path.join(DM, 'tools/patch_nso.py'), src, tmp, f'subsdk{k}'], stdout=log, stderr=subprocess.STDOUT, env=env)
        if r.returncode or not os.path.isfile(os.path.join(tmp, f'subsdk{k}.patched.bin')):
            failed.append(f'{nm}/subsdk{k}'); shutil.rmtree(tmp, ignore_errors=True); continue
        os.makedirs(out, exist_ok=True)
        try: os.remove(os.path.join(out, f'subsdk{k}.src'))
        except FileNotFoundError: pass
        for f in os.listdir(tmp):
            if f.startswith(f'subsdk{k}.'): shutil.move(os.path.join(tmp, f), os.path.join(out, f))
        shutil.rmtree(tmp, ignore_errors=True)
        open(os.path.join(out, f'subsdk{k}.src'), 'w').write(stamp + '\n')
        print(f'PROGRESS {i + 1}/{len(todo)}', flush=True)
    if failed: raise RuntimeError('could not prepare ' + ', '.join(failed) + f': see {log.name}')
    print('DONE', flush=True)

def mod_shaders(a):
    # Mods with shaders of their own (a changed .bfsha, a new effect): the game would hand the engine shaders the pack lacks, which then draw nothing until a capture
    # is translated on the next start, and captures miss the vertex / pixel pairing and compute facts a full scan has. So the mods' RomFS is scanned as setup scans the
    # game's (shader_split.py), and the shaders the pack does not have are translated with their pairs and facts and merged into it, before the game starts
    log = open(os.path.join(a.work, 'setup.log'), 'a', buffering=1); py = sys.executable
    env = dict(os.environ, PYTHONUNBUFFERED='1', PATH=a.bin + os.pathsep + os.environ.get('PATH', ''))
    tool = lambda n: os.path.join(a.bin, n)
    def run(cmd, **kw):
        log.write('$ ' + ' '.join(map(str, cmd)) + '\n')
        r = subprocess.run(list(map(str, cmd)), cwd=a.bin, stdout=log, stderr=subprocess.STDOUT, env=kw.pop('env', env), **kw)
        if r.returncode: raise RuntimeError(f'{os.path.basename(str(cmd[1]))} failed ({r.returncode}): see {log.name}')
    roots = [r for r in a.mod_shaders.split(':') if r and os.path.isdir(r)]
    log.write(f'== {time.strftime("%H:%M:%S")} mod shaders: {", ".join(roots) or "no mod folders"}\n')
    trinity_index(a, roots, log)
    if not roots: print('DONE', flush=True); return
    chain = subprocess.run([py, chain_tool('dmsh_chain.py')], capture_output=True, text=True, env=env).stdout.strip()
    pak = os.path.join(a.out, 'shaders.pak'); have, pchain = pak_keys(pak)
    if pchain != chain: raise RuntimeError(f'the shader pack is version {pchain}, this app makes {chain}: set the game up again')
    mw = os.path.join(a.work, 'mods'); shutil.rmtree(mw, ignore_errors=True)
    pkg, cache = os.path.join(mw, 'pkg'), os.path.join(mw, 'shader_cache'); vk, built = os.path.join(mw, 'vk', 'b-' + chain), os.path.join(cache, 'b-' + chain)
    smap, facts, pairs = (os.path.join(mw, f) for f in ('map.tsv', 'facts.tsv', 'pairs.tsv'))
    os.makedirs(vk)
    print('STEP 1/3 find the mods\' shaders', flush=True)
    if PROFILE.get('shader_oodle', 'off') == 'on' and os.path.isfile(tool('dmoodle')):   # (Trinity games: a mod's own packs are Oodle-compressed too)
        env.update(DM_OODLE_HOST=tool('dmoodle'), DM_OODLE_MODULES=os.path.join(a.out, 'patched'), DM_OODLE_FILTER='BNSH')
    run([py, chain_tool('shader_split.py'), ','.join(roots), ','.join('-' for _ in roots), pkg, smap, facts, pairs])
    new = []
    for ln in open(smap, encoding='utf-8'):
        c = ln.rstrip('\n').split('\t')
        if len(c) > 3 and not ln.startswith(('#', 'package\t')) and bytes.fromhex(c[3][:16]) not in have: new.append(c)
    log.write(f'mod shaders: {len(new)} the pack does not have\n')
    if not new: shutil.rmtree(mw, ignore_errors=True); print('DONE', flush=True); return
    keys = [c[3] for c in new]
    print(f'STEP 2/3 translate {len(keys)} shaders', flush=True)
    gate = os.path.isfile(tool('dmsh_gate')) and os.path.isfile('/proc/meminfo')
    xenv = dict(XLATE=tool('dmsh_gate'), DM_GATE_EXEC=xlate_tool(a), DM_GATE_SLOTS=env.get('J', '8'), DM_GATE_DIR=mw) if gate else dict(XLATE=xlate_tool(a))
    benv = dict(env, DMSH_SPV_ONLY='1', VK_SPV_OUT=vk, **xenv, DMSH_CAS=os.path.join(mw, 'cas'), WORK=mw, DMSH_SOURCE_MAP=smap, DMSH_FACTS=facts, DMSH_PAIRS=pairs)
    try: run([py, chain_tool('dmsh_build.py'), pkg, cache, *keys], env=benv)
    except RuntimeError as e: log.write(f'mod shaders: {e}; the ones translated are kept\n')
    ok = [k for k in keys if os.path.exists(os.path.join(vk, k + '.spv')) and os.path.exists(os.path.join(built, k + '_b.json'))]
    for k in keys:
        if k not in ok:
            log.write(f'mod shader {k}: not translated\n')
            if os.path.exists(os.path.join(vk, k + '.spv')): os.unlink(os.path.join(vk, k + '.spv'))
    for k in ok: shutil.copyfile(os.path.join(built, k + '_b.json'), os.path.join(vk, k + '_b.json'))
    if not ok: shutil.rmtree(mw, ignore_errors=True); print('DONE', flush=True); return
    print('STEP 3/3 pack the shaders', flush=True)
    run([py, os.path.join(DM, 'android/tools/vk_meta.py'), vk, vk, built])
    small = os.path.join(mw, 'new.pak'); run([py, os.path.join(DM, 'android/tools/spv_pak.py'), vk, small])
    pak_merge(pak, small)
    gmap = os.path.join(a.out, 'shader_map.tsv'); got = set(ok)   # the engine reads the map at start: the keys and their stage, with where they came from
    with open(gmap, 'a', encoding='utf-8') as f: f.writelines('\t'.join(c[:4] + ['/mods' + c[4] if len(c) > 4 else '/mods']) + '\n' for c in new if c[3] in got)
    log.write(f'mod shaders: {len(ok)} of {len(keys)} translated and added to the pack\n')
    shutil.rmtree(mw, ignore_errors=True)
    print('DONE', flush=True)

def live_yield():
    # beside the running game (inherited by every tool started from here): the lowest priority, the phone's small cores only (the game keeps the fast ones), and
    # first in line for Android's low-memory killer (oom_score_adj 1000), so a phone short of memory ends this translation, not the game; the shader then waits for the next start
    try: os.nice(10)
    except OSError: pass
    try:
        with open('/proc/self/oom_score_adj', 'w') as f: f.write('1000')
    except OSError: pass
    top = {}
    for c in range(os.cpu_count() or 0):
        try: top[c] = int(open(f'/sys/devices/system/cpu/cpu{c}/cpufreq/cpuinfo_max_freq').read())
        except (OSError, ValueError): pass
    small = {c for c, f in top.items() if f == min(top.values())} if len(set(top.values())) > 1 else set()
    if small:
        try: os.sched_setaffinity(0, small)
        except (OSError, AttributeError): pass

def live_publish(live, vk, rows):
    # the game is running: its shaders go where the engine looks while it runs (nvn_vk.c live_check), files first, then their map rows, then the generation the engine
    # watches; the next start finds them in the pack (merged above) and clears this folder
    os.makedirs(live, exist_ok=True)
    for r in rows:
        for ext in ('.spv', '.vkr', '.gl.spv'):
            f = os.path.join(vk, r[3] + ext)
            if os.path.exists(f): shutil.copyfile(f, os.path.join(live, r[3] + ext + '.part')); os.replace(os.path.join(live, r[3] + ext + '.part'), os.path.join(live, r[3] + ext))
    with open(os.path.join(live, 'map.tsv'), 'a', encoding='utf-8') as f: f.writelines('\t'.join(map(str, r)) + '\n' for r in rows)
    gen = os.path.join(live, 'gen'); open(gen + '.part', 'w').write(f'{time.time_ns()}\n'); os.replace(gen + '.part', gen)

def captures(a):
    # The profile's map places each in-memory shader at a fixed index of <stage>_other.bin; the package is written with the captured ones there and an empty record
    # in each other slot (never read: only the captured keys are translated). They are translated on their own and merged into the shader pack, so nothing
    # from the first setup has to be kept.
    # Captured shaders the map does not know (the profile's slots only list those its recording reached) go after the slots in <stage>_other.bin, the stage from the
    # shader program header (shader_split.py nvn_captured); they are translated in a run of their own that may fail without costing the others, and the ones translated
    # are added to the game's shader_map.tsv. Compute ones wait for the next full setup (their thread group comes from shader_split's facts)
    sys.path.insert(0, os.path.dirname(chain_tool('shader_split.py'))); import shader_split
    log = open(os.path.join(a.work, 'setup.log'), 'a', buffering=1); py = sys.executable
    env = dict(os.environ, PYTHONUNBUFFERED='1', PATH=a.bin + os.pathsep + os.environ.get('PATH', ''))
    def run(cmd, **kw):
        log.write('$ ' + ' '.join(map(str, cmd)) + '\n')
        r = subprocess.run(list(map(str, cmd)), cwd=a.bin, stdout=log, stderr=subprocess.STDOUT, env=kw.pop('env', env), **kw)
        if r.returncode: raise RuntimeError(f'{os.path.basename(str(cmd[1]))} failed ({r.returncode}): see {log.name}')
    chain = subprocess.run([py, chain_tool('dmsh_chain.py')], capture_output=True, text=True, env=env).stdout.strip()
    pak = os.path.join(a.out, 'shaders.pak'); have, pchain = pak_keys(pak)
    if pchain != chain: raise RuntimeError(f'the shader pack is version {pchain}, this app makes {chain}: set the game up again')
    slots = {}
    for ln in open(PROFILE.table('shader_map.tsv'), encoding='utf-8'):
        c = ln.rstrip('\n').split('\t')
        if len(c) > 4 and c[4].startswith('/nvn_capture/'): slots[c[3]] = (c[0], int(c[1]))
    gmap = os.path.join(a.out, 'shader_map.tsv'); mapped = set()
    if os.path.exists(gmap):
        for ln in open(gmap, encoding='utf-8'):
            c = ln.rstrip('\n').split('\t')
            if len(c) > 3 and not ln.startswith('#'): mapped.add(c[3])
    print(f'STEP 1/3 read the captured shaders', flush=True)
    new, extra = [], []
    for f in sorted(os.listdir(a.captures)) if os.path.isdir(a.captures) else []:
        k = f[:-5]
        if not f.endswith('.code') or bytes.fromhex(k) in have or (k not in slots and k in mapped): continue
        if not os.path.exists(os.path.join(a.captures, k + '.ctl')): continue
        ctl, code = open(os.path.join(a.captures, k + '.ctl'), 'rb').read(), open(os.path.join(a.captures, f), 'rb').read()
        if shader_split.skey(ctl, code) != k: log.write(f'capture {k}: the saved files do not hash to their key, skipped\n'); continue
        if k in slots: new.append((k, ctl, code)); continue
        st = 'cs' if code[:4] == shader_split.CS_MAGIC else shader_split.SPH_STAGE.get((struct.unpack_from('<I', code, 0x30)[0] >> 10) & 0xf) if len(code) >= 0x34 else None
        why = 'no stage in the shader program header' if st is None else 'compute: waits for the next full setup' if st == 'cs' else shader_split.check(f'nvn_capture/{k}', st, ctl, code)
        if why: log.write(f'capture {k} (not in the shader map): {why}, skipped\n'); continue
        extra.append((k, st, ctl, code))
    if not new and not extra: print('DONE', flush=True); return
    cw = os.path.join(a.work, 'capture'); shutil.rmtree(cw, ignore_errors=True)
    pkg, cache = os.path.join(cw, 'pkg'), os.path.join(cw, 'shader_cache'); vk, built = os.path.join(cw, 'vk', 'b-' + chain), os.path.join(cache, 'b-' + chain)
    os.makedirs(pkg); os.makedirs(vk)
    got = {k: (ctl, code) for k, ctl, code in new}
    recs, rows = {}, []   # package name → records; the source map rows dmsh_build finds them by
    for name in sorted({p for p, _ in slots.values()}):
        recs[name] = []
        for i, k in sorted((i, k) for k, (p, i) in slots.items() if p == name):
            assert i == len(recs[name]), f'{name}: index {i} out of order'
            ctl, code = got.get(k, (b'', b''))
            rows.append((name, i, shader_split.STAGE_NAME[name[:2]], k, f'/nvn_capture/{k}'))
            rec = bytearray(b'BTCDBTCD' + bytes(0x30)); struct.pack_into('<2I', rec, 0x28, len(ctl), len(code)); recs[name].append(bytes(rec) + code + ctl)
    added = []
    for k, st, ctl, code in extra:
        name = f'{st}_other.bin'; r = recs.setdefault(name, [])
        added.append((name, len(r), shader_split.STAGE_NAME[st], k, f'/nvn_capture/{k}')); rows.append(added[-1])
        rec = bytearray(b'BTCDBTCD' + bytes(0x30)); struct.pack_into('<2I', rec, 0x28, len(ctl), len(code)); r.append(bytes(rec) + code + ctl)
    for name, r in recs.items(): open(os.path.join(pkg, name), 'wb').write(b''.join(r))
    smap = os.path.join(cw, 'capture_map.tsv')
    with open(smap, 'w', encoding='utf-8') as f: f.write('package\tindex\tstage\tdm_ctl_sha16\tsource\n'); f.writelines('\t'.join(map(str, r)) + '\n' for r in rows)
    print(f'STEP 2/3 translate {len(new) + len(extra)} shaders', flush=True)
    benv = dict(env, DMSH_SPV_ONLY='1', VK_SPV_OUT=vk, XLATE=xlate_tool(a), DMSH_CAS=os.path.join(cw, 'cas'), WORK=cw, DMSH_SOURCE_MAP=smap)
    if got: run([py, chain_tool('dmsh_build.py'), pkg, cache, *got], env=benv)
    if added:
        try: run([py, chain_tool('dmsh_build.py'), pkg, cache, *(r[3] for r in added)], env=benv)
        except RuntimeError as e: log.write(f'the captured shaders not in the shader map: {e}; the ones translated are kept\n')
        ok = [r for r in added if os.path.exists(os.path.join(vk, r[3] + '.spv')) and os.path.exists(os.path.join(built, r[3] + '_b.json'))]
        for r in added:
            if r not in ok:
                log.write(f'capture {r[3]} (not in the shader map): not translated\n')
                if os.path.exists(os.path.join(vk, r[3] + '.spv')): os.unlink(os.path.join(vk, r[3] + '.spv'))
        added = ok
    for k in [*got, *(r[3] for r in added)]: shutil.copyfile(os.path.join(built, k + '_b.json'), os.path.join(vk, k + '_b.json'))
    if not got and not added: shutil.rmtree(cw, ignore_errors=True); print('DONE', flush=True); return
    print(f'STEP 3/3 pack the shaders', flush=True)
    run([py, os.path.join(DM, 'android/tools/vk_meta.py'), vk, vk, built])
    small = os.path.join(cw, 'new.pak'); run([py, os.path.join(DM, 'android/tools/spv_pak.py'), vk, small])
    pak_merge(pak, small)
    if a.live: live_publish(a.live, vk, [r for r in rows if r[3] in got] + added)
    if added:   # the engine reads the map at start: the next one finds these keys and their stage
        with open(gmap, 'a', encoding='utf-8') as f: f.writelines('\t'.join(map(str, r)) + '\n' for r in added)
        log.write(f'{len(added)} captured shaders not in the shader map translated and added to it\n')
    shutil.rmtree(cw, ignore_errors=True)
    print('DONE', flush=True)

if __name__ == '__main__':
    try: main()
    except Exception as e: print(f'FAILED {e}', flush=True); sys.exit(1)
