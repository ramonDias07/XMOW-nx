#!/usr/bin/env python3
r"""Profile-guided optimisation, step 2 of 3 (xmow; from lp3-nx's tools/pgo_merge.py, itself from sa2-nx, GPL-3.0).

Step 1 is the instrumented NRO (tools/build.ps1 with -CmakeExtra -DXMOW_PGO=generate, see docs/build.md), played
on the console: it writes pgo/xmow_pgo_<N>.stream next to the NRO (src/xmow_pgo.cpp). Copy that pgo folder to the PC and run:

  python tools/pgo_merge.py <folder with the .stream files> [<profile folder>] [--gen-build <ELF/NRO>] [--all]

Every session's counts are added into the .gcda files of the profile folder (gcov-tool merge-stream). Default output:
<repo>/pgo (the build's XMOW_PGO_DIR): one .gcda per object, named by the object's path in the build folder with # for each
separator. The streams name the files they fill with the profile folder of the PC that built the instrumented NRO:
merge on that PC. Step 3: tools/build.ps1 with -DXMOW_PGO=use -DXMOW_SWITCH_LTO=ON (docs/build.md).

merge-stream ADDS to .gcda files already there: this stops when the profile folder already has .gcda files (move them
aside first). The folder must hold ONE stream unless --all is given (several sessions of the SAME instrumented build);
with --gen-build <instrumented ELF or NRO> no stream may be older than that build (a leftover stream of another build
would be merged and its functions skipped on a checksum mismatch). After a merge the use build's log should have no
"mismatch" line.
"""
import os
import subprocess
import sys
import time

_DKP = os.environ.get('DEVKITPRO', '/opt/devkitpro')
TOOL = os.path.join(_DKP, 'devkitA64/bin/aarch64-none-elf-gcov-tool' + ('.exe' if os.name == 'nt' else ''))


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))  # repository root
    args = sys.argv[1:]
    many = '--all' in args
    args = [a for a in args if a != '--all']
    gen_build = None
    if '--gen-build' in args:
        i = args.index('--gen-build')
        gen_build = args[i + 1]
        del args[i:i + 2]
    streams = args[0]
    out = os.path.abspath(args[1]) if len(args) > 1 else os.path.join(root, 'pgo')
    if not os.path.exists(TOOL):
        sys.exit('gcov-tool not found: ' + TOOL)
    files = sorted(f for f in os.listdir(streams) if f.startswith('xmow_pgo_') and f.endswith('.stream'))
    if not files:
        sys.exit('no xmow_pgo_*.stream in ' + streams)
    # One training race, one stream; none older than the instrumented build.
    for f in files:
        print('  %s written %s' % (f, time.strftime('%Y-%m-%d %H:%M',
                                                    time.localtime(os.path.getmtime(os.path.join(streams, f))))))
    if len(files) > 1 and not many:
        sys.exit('%d streams in %s: one training race makes one stream, so another is probably left over from an older '
                 'build (its functions would not match). Keep only this session\'s stream, or pass --all to merge '
                 'several sessions of the SAME instrumented build' % (len(files), streams))
    if gen_build:
        if not os.path.exists(gen_build):
            sys.exit('--gen-build: no such file ' + gen_build)
        built = os.path.getmtime(gen_build)
        old = [f for f in files if os.path.getmtime(os.path.join(streams, f)) < built]
        if old:
            sys.exit('stream(s) older than the instrumented build %s (%s): %s' % (
                gen_build, time.strftime('%Y-%m-%d %H:%M', time.localtime(built)), ', '.join(old)))
    os.makedirs(out, exist_ok=True)
    if any(f.endswith('.gcda') for f in os.listdir(out)):
        sys.exit(out + ' already has .gcda files: move them aside first (merge-stream would add to them)')
    for f in files:
        path = os.path.join(streams, f)
        print('merging %s (%.1f MB)' % (f, os.path.getsize(path) / 1048576.0), flush=True)
        r = subprocess.run([TOOL, 'merge-stream', path])
        if r.returncode:
            sys.exit('gcov-tool merge-stream failed on ' + path)
    count = sum(1 for f in os.listdir(out) if f.endswith('.gcda'))
    if not count:
        sys.exit('no .gcda file in %s after merging: the streams name another folder (the instrumented build profile folder; '
                 'merge on the PC that built the '
                 'instrumented NRO)' % out)
    r = subprocess.run([sys.executable, os.path.join(root, 'tools', 'pgo_summary.py'), out, str(len(files))])
    if r.returncode:
        sys.exit('pgo_summary.py failed')
    print('%d session(s) merged into %d file(s) in %s' % (len(files), count, out))


if __name__ == '__main__':
    main()
