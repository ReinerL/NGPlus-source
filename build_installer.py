"""Build NGPlus's Setup.exe from the release zip.

    python build_installer.py FarCryNGPlus-0.7.0.zip

The installer carries exactly the files of the zip download: the script
unpacks the zip, draws the installer's pages
(Mods/FarCryNGPlus/tools/release/installer/make_installer_art.py, needs
Pillow and the Bahnschrift font of Windows 10/11) and compiles NGPlus.iss with
Inno Setup 6 (ISCC.exe). Setup.exe is written to build\\installer.
"""
import os
import re
import shutil
import subprocess
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
INSTALLER = os.path.join(HERE, 'Mods', 'FarCryNGPlus', 'tools', 'release', 'installer')
BUILD = os.path.join(HERE, 'build')
ISCC_PATHS = [
    os.path.join(os.environ.get('LOCALAPPDATA', ''), 'Programs', 'Inno Setup 6', 'ISCC.exe'),
    os.path.join(os.environ.get('ProgramFiles(x86)', ''), 'Inno Setup 6', 'ISCC.exe'),
    os.path.join(os.environ.get('ProgramFiles', ''), 'Inno Setup 6', 'ISCC.exe'),
]


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    zip_path = os.path.abspath(sys.argv[1])
    m = re.search(r'FarCryNGPlus-([0-9.]+)\.zip$', zip_path)
    if not m:
        sys.exit('expected FarCryNGPlus-<version>.zip')
    iscc = next((p for p in [shutil.which('ISCC') or ''] + ISCC_PATHS if p and os.path.isfile(p)), None)
    if not iscc:
        sys.exit('Inno Setup 6 not found (winget install JRSoftware.InnoSetup)')

    stage, art, out = (os.path.join(BUILD, n) for n in ('installer_stage', 'installer_art', 'installer'))
    for d in (stage, art):
        shutil.rmtree(d, ignore_errors=True)
    os.makedirs(out, exist_ok=True)
    with zipfile.ZipFile(zip_path) as z:
        z.extractall(stage)
        payload = sum(i.file_size for i in z.infolist())
    subprocess.run([sys.executable, os.path.join(INSTALLER, 'make_installer_art.py'), art], check=True)
    subprocess.run([iscc, '/Q', '/DAppVersion=' + m.group(1), '/DStageDir=' + stage, '/DArtDir=' + art,
                    '/DPayloadBytes=%d' % payload, '/DReleaseStage=alpha', '/DOutputDir=' + out,
                    os.path.join(INSTALLER, 'NGPlus.iss')], check=True)
    print('wrote %s' % os.path.join(out, 'FarCryNGPlus-%s-Setup.exe' % m.group(1)))


if __name__ == '__main__':
    main()
