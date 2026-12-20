"""Build/run a hidden-window x86 D3D9 smoke test using a temporary game layout."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

project=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(project/'tools'))
from live_package import ATLAS, TEX

folder=Path(sys.argv[1]).resolve()
zig=os.getenv('ZIG') or shutil.which('zig') or project.parent/'chunithm-handviewer/grid/_tools/ziglang/ziglang/zig.exe'
with tempfile.TemporaryDirectory(dir=os.getenv('OPENCODE_TMPDIR')) as tmp:
    t=Path(tmp)
    g=t/'game'
    pkg=t/'AvatarBackup/Native-act05-v4'
    pkg.mkdir(parents=True)
    for f in ('charts.bin','live.ini'):shutil.copy2(folder/f,pkg/f)
    for f in ('CHU_UI_Playing_01_v10.srd','CHU_UI_Common_Avatar_Position_00.srd'):shutil.copy2(folder/f,pkg/f)
    shutil.copytree(folder/'skins',pkg/'skins')
    (g/'bin').mkdir(parents=True)
    (g/ATLAS).parent.mkdir(parents=True)
    shutil.copy2(folder/'texture'/TEX.name,g/ATLAS)
    exe=t/'mascot_device.exe'
    subprocess.run([zig,'c++','-target','x86-windows-gnu','-std=c++17','-O2','-UNDEBUG','-DNOMINMAX','-DWIN32_LEAN_AND_MEAN','-Isrc','tests/mascot_device.cpp','-ld3d9','-luser32','-o',exe],cwd=project,check=True)
    subprocess.run([exe,g/'bin'],check=True,timeout=15)
    subprocess.run([exe,g/'bin','ex'],check=True,timeout=15)
