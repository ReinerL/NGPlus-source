"""Build NGPlus's CryGame.dll from this source.

    python build_crygame.py --sdk "<Far Cry>\\SDKFILES\\Sources\\CryGame C++\\Solution1"

--sdk is the Solution1 folder of the CryENGINE MOD SDK 1.4 for Far Cry. Its
STLPORT and binksdk folders are not part of this repository; the script
copies them next to this repository's CryGame and CryCommon the first time
(both are in .gitignore).

The toolchain is the one Crytek built CryGame with (see README.md); pass its
folders with the options below when they are installed elsewhere. The DLL is
written to build\\CryGame.dll.
"""
import argparse
import glob
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
SOLUTION = os.path.join(HERE, 'SDKFILES', 'Sources', 'CryGame C++', 'Solution1')
BUILD = os.path.join(HERE, 'build')

FLAGS = ['/nologo', '/c', '/Ox', '/Ot', '/Oy', '/Ob2', '/Oi', '/Og',
         '/G7', '/GF', '/GS-', '/MD', '/EHsc', '/GR',
         '/DWIN32', '/DNDEBUG', '/D_RELEASE', '/DUSE_GAME_DLL',
         '/D_WINDOWS', '/D_USRDLL', '/DCRYGAME_EXPORTS',
         '/D_CPU_X86', '/DNOT_USE_DIVX_SDK',
         '/W0']
LIBS = ['msvcrt.lib', 'msvcprt.lib', 'kernel32.lib', 'user32.lib',
        'advapi32.lib', 'shell32.lib', 'ole32.lib', 'oleaut32.lib',
        'winmm.lib', 'ws2_32.lib', 'version.lib', 'wininet.lib',
        'dbghelp.lib', 'gdi32.lib', 'Shlwapi.lib']


def sdk_folders(sdk):
    for name in ('STLPORT', 'binksdk'):
        dst = os.path.join(SOLUTION, name)
        if os.path.isdir(dst):
            continue
        src = os.path.join(sdk or '', name)
        if not sdk or not os.path.isdir(src):
            sys.exit('%s is missing: pass --sdk with the MOD SDK\'s Solution1 folder' % dst)
        print('copying %s from the SDK' % name)
        shutil.copytree(src, dst)


def environment(a):
    env = os.environ.copy()
    env['INCLUDE'] = ';'.join([
        os.path.join(SOLUTION, 'STLPORT', 'stlport'),  # STLport must come first
        os.path.join(a.vs2003, 'include'),
        os.path.join(a.toolkit, 'include'),
        os.path.join(a.psdk, 'include'),
        os.path.join(SOLUTION, 'CryCommon'),
        os.path.join(SOLUTION, 'CryGame'),
        os.path.join(a.dxsdk, 'Include'),
    ])
    env['LIB'] = ';'.join([
        os.path.join(a.vs2003, 'lib'),
        os.path.join(a.toolkit, 'lib'),
        os.path.join(a.psdk, 'Lib'),
        os.path.join(a.dxsdk, 'Lib', 'x86'),
        os.path.join(SOLUTION, 'binksdk'),
    ])
    env['PATH'] = os.path.join(a.toolkit, 'bin') + ';' + env.get('PATH', '')
    return env


def compile_one(job):
    cl, env, src, obj = job
    r = subprocess.run([cl] + FLAGS + [os.path.basename(src), '/Fo' + obj], env=env,
                       cwd=os.path.dirname(src), capture_output=True, text=True, errors='replace')
    errors = [l.strip() for l in (r.stdout + r.stderr).splitlines() if 'error' in l.lower()]
    return src, r.returncode, errors


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--sdk', help="the MOD SDK's Solution1 folder (for STLPORT and binksdk)")
    ap.add_argument('--toolkit', default=r'C:\Program Files (x86)\Microsoft Visual C++ Toolkit 2003')
    ap.add_argument('--vs2003', default=r'C:\VS2003',
                    help='a folder with include and lib of Visual Studio .NET 2003 (Vc7)')
    ap.add_argument('--psdk', default=r'C:\PSDK2003\common')
    ap.add_argument('--dxsdk', default=r'C:\Program Files (x86)\Microsoft DirectX SDK (June 2010)')
    ap.add_argument('--jobs', type=int, default=os.cpu_count() or 4)
    a = ap.parse_args()

    sdk_folders(a.sdk)
    env = environment(a)
    cl = os.path.join(a.toolkit, 'bin', 'cl.exe')
    link = os.path.join(a.toolkit, 'bin', 'link.exe')
    objdir = os.path.join(BUILD, 'obj')
    os.makedirs(objdir, exist_ok=True)
    sources = sorted(glob.glob(os.path.join(SOLUTION, 'CryGame', '*.cpp')))
    objs = [os.path.join(objdir, os.path.splitext(os.path.basename(s))[0] + '.obj') for s in sources]

    print('compiling %d files' % len(sources))
    failed = []
    with ThreadPoolExecutor(max_workers=a.jobs) as pool:
        for src, code, errors in pool.map(compile_one, [(cl, env, s, o) for s, o in zip(sources, objs)]):
            if code:
                failed.append(os.path.basename(src))
                print('FAILED %s' % os.path.basename(src))
                for e in errors[:5]:
                    print('  ' + e)
    if failed:
        sys.exit('%d files failed' % len(failed))

    out = os.path.join(BUILD, 'CryGame.dll')
    r = subprocess.run([link, '/nologo', '/DLL', '/IMPLIB:' + os.path.join(objdir, 'CryGame.lib'),
                        '/OUT:' + out] + objs + LIBS, env=env, capture_output=True, text=True, errors='replace')
    if r.returncode:
        print((r.stdout + r.stderr).strip())
        sys.exit('link failed')
    print('wrote %s (%d bytes)' % (out, os.path.getsize(out)))


if __name__ == '__main__':
    main()
