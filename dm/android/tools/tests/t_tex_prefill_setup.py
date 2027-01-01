#!/usr/bin/env python3
# setup_game.py's texture step (tex_prefill): what it leaves for each answer of the tool, that the tool is asked with the player's Texture format, and that Full decode starts
# nothing. The tool is a stand-in that writes down what it was called with; its real answers per GPU are dm/gfx/tests/simdev/t_nrinit.c's.
# Run: python3 -I dm/android/tools/tests/t_tex_prefill_setup.py
import argparse, os, subprocess, sys, tempfile
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import setup_game as sg

checks = fails = 0
def check(ok, what):
    global checks, fails
    checks += 1; fails += not ok; print(('✓ ' if ok else '✗ ') + what)

TOOL = '''#!/bin/sh
echo "$*" >> "{log}"; env | grep "^DM_" >> "{log}"
while [ $# -gt 0 ]; do [ "$1" = --out ] && out=$2; shift; done
[ {rc} = 0 ] && [ -n "$out" ] && echo pack > "$out"
exit {rc}
'''
def run(rc, env_txt='', pack=True, gpu=''):
    """the step on a game folder with a pack from before: (the marker's words, whether a pack is there and whose, the tool's calls)"""
    with tempfile.TemporaryDirectory() as d:
        out, bin_, log = os.path.join(d, 'out'), os.path.join(d, 'bin'), os.path.join(d, 'tool.log'); os.makedirs(os.path.join(out, 'RomFS')); os.makedirs(os.path.join(out, 'texcache')); os.makedirs(bin_)
        t = os.path.join(bin_, 'tex_prefill'); open(t, 'w').write(TOOL.format(rc=rc, log=log)); os.chmod(t, 0o755)
        if env_txt: open(os.path.join(out, 'env.txt'), 'w').write(env_txt)
        if gpu: open(os.path.join(out, 'gpu_textures.txt'), 'w').write(gpu + '\n')
        pak, done = os.path.join(out, 'texcache', 'prefill.pak'), os.path.join(out, 'texcache', 'prefill.done')
        if pack: open(pak, 'w').write('old\n')
        with open(os.path.join(d, 'setup.log'), 'w') as lf: sg.tex_prefill(argparse.Namespace(out=out, bin=bin_, work=d), lf, lambda: None)
        rd = lambda p: open(p).read().strip() if os.path.isfile(p) else None
        return rd(done), rd(pak), rd(log) or ''
V = sg.TEX_PREFILL_VERSION
sg.shutil.disk_usage = lambda p: argparse.Namespace(free=100 << 30)   # (room enough, whatever this PC has)
check(run(0)[:2] == (f'{V} ok', 'pack'), 'converted: marked, the new pack in place of the old one')
check(run(4)[:2] == (f'{V} bc', None), 'the GPU has BC textures: marked, the pack from before gone')
check(run(6)[:2] == (f'{V} decode', None), 'the engine decodes them on this GPU: marked as that, the pack from before gone')
check(run(3)[0] == f'{V} failed 3', 'the tool failed: marked with why')
r = run(0, 'DM_VK_BC_TRANSCODE=on\nDM_SCALER=sgsr\n'); check('DM_VK_BC_TRANSCODE=on' in r[2] and r[0] == f'{V} ok', "the player's Compact: the tool is asked with it")
r = run(0, 'DM_NR_NO_BC=1\n'); check('DM_NR_NO_BC=1' in r[2] and 'DM_VK_BC_TRANSCODE' not in r[2], 'Auto: the test switch handed on, no texture format')
r = run(0, 'DM_VK_BC_TRANSCODE=off\n'); check(r == (None, 'old', ''), "the player's Full decode: the tool not run, the pack from before kept, no marker (asked again once it is switched back)")
PV = 'DM_VK_DRIVER=/d/panvk.so\n'
r = run(0, PV, gpu='compact package'); check('DM_VK_BC_TRANSCODE=on' in r[2] and r[:2] == (f'{V} ok', 'pack'), 'a driver package that converts: the tool is told to, whatever the phone\'s own driver would do')
r = run(0, PV, gpu='compact stock'); check('DM_VK_BC_TRANSCODE' not in r[2], 'the package chosen since the last start: the word was the other driver\'s, the tool decides')
r = run(0, PV + 'DM_VK_BC_TRANSCODE=etc2\n', gpu='compact package'); check('DM_VK_BC_TRANSCODE=etc2' in r[2], 'the player\'s own word stays')
check(run(6, PV, gpu='compact package')[0] == f'{V} left' and run(6, gpu='compact stock')[0] == f'{V} left', 'the engine converts, the tool would not: marked so that it is not asked at every start')
check(run(6, gpu='decode stock')[0] == f'{V} decode' and run(6, PV, gpu='decode package')[0] == f'{V} decode', 'the engine decodes: marked as that, asked again once it does not')
sg.shutil.disk_usage = lambda p: argparse.Namespace(free=2 << 30)
r = run(0); check(r == (f'{V} space', None, ''), 'too little room: nothing started')

with tempfile.TemporaryDirectory() as d:   # the feeder for the games whose packs the tool can not read: it asks first, and starts no decoder where nothing is to be done
    for rc in (4, 6):
        t = os.path.join(d, 'tool'); log = os.path.join(d, f'log{rc}'); open(t, 'w').write(TOOL.format(rc=rc, log=log)); os.chmod(t, 0o755)
        p = subprocess.run([sys.executable, os.path.join(sg.HERE, 'tex_prefill_trinity.py'), '--romfs', d, '--tool', t, '--oodle', '/nonexistent', '--modules', d, '--out', os.path.join(d, 'pak')], capture_output=True, text=True)
        check(p.returncode == rc and open(log).read().split('\n')[0] == '--gpu-check-only', f'the feeder: exit {rc} handed on (got {p.returncode})')
print(f'{checks} checks, {fails} failed'); sys.exit(fails != 0)
