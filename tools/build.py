"""Build bmw_diagnostics.so (SH4) or run host builds, then package.

  python tools/build.py --sh4       cross build + ZIP in out/ (never deploys)
  python tools/build.py --host      host build of the module objects (syntax/ABI check)
Needs the QNX 6.3 toolchain (QNX_HOST/QNX_TARGET, default C:/QNX630) for --sh4.
The catalog (catalog/) is shipped inside the plugin directory.
"""
import argparse
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCES = ['src/module.c', 'src/app.c', 'src/catalog.c', 'src/proto.c', 'src/transport_shared.c',
           'third_party/cfw-diag/client.c', 'third_party/cfw-diag/moip.c']
FLAGS = ['-std=gnu99', '-Os', '-Wall', '-Wextra', '-fPIC', '-Isrc', '-Ithird_party/cfw-diag']


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def toolchain(sh4):
    env = os.environ.copy()
    if not sh4:
        return env, ['gcc'], None
    host = Path(env.get('QNX_HOST', 'C:/QNX630/host/win32/x86'))
    env.update(QNX_HOST=str(host), QNX_TARGET=env.get('QNX_TARGET', 'C:/QNX630/target/qnx6'))
    env['PATH'] = str(host / 'usr/bin') + os.pathsep + env['PATH']
    exe = '.exe' if os.name == 'nt' else ''
    return env, [str(host / 'usr/bin' / ('ntosh-gcc-3.3.5' + exe)), '-m4', '-ml', '-D_QNX_SOURCE'], \
        str(host / 'usr/bin' / ('ntosh-strip' + exe))


def check_elf(path):
    d = Path(path).read_bytes()
    if d[:6] != b'\x7fELF\x01\x01' or struct.unpack_from('<H', d, 18)[0] != 42 or struct.unpack_from('<H', d, 16)[0] != 3:
        raise ValueError('Expected SH4 ELF32 little-endian shared object')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    g = p.add_mutually_exclusive_group(required=True)
    g.add_argument('--sh4', action='store_true')
    g.add_argument('--host', action='store_true')
    args = p.parse_args()
    env, cc, strip = toolchain(args.sh4)
    flags = ['-W' if f == '-Wextra' and args.sh4 else f for f in FLAGS]   # gcc 3.3.5
    out = ROOT / 'out' / ('sh4' if args.sh4 else 'host')
    out.mkdir(parents=True, exist_ok=True)
    objs = []
    for src in SOURCES:
        obj = out / (Path(src).stem + '.o')
        subprocess.run([*cc, *flags, '-c', src, '-o', str(obj)], cwd=ROOT, env=env, check=True)
        objs.append(str(obj))
    if args.host:
        print('host objects OK')
        return
    so = out / 'bmw_diagnostics.so'
    link = [*cc, *objs, '-shared', '-Wl,-z,defs', '-lsocket', '-o', str(so)]
    subprocess.run(link, cwd=ROOT, env=env, check=True)
    subprocess.run([strip, str(so)], cwd=ROOT, env=env, check=True)
    check_elf(so)
    fields = dict(l.split('=', 1) for l in (ROOT / 'packaging/plugin.ini').read_text().splitlines() if '=' in l)
    version = fields['version']
    zip_path = ROOT / 'out' / f'bmw-diagnostics-{version}.zip'
    prefix = 'plugins/bmw-diagnostics/'
    files = {'plugin.ini': ROOT / 'packaging/plugin.ini', 'bmw_diagnostics.so': so}
    for f in sorted((ROOT / 'catalog').rglob('*')):
        if f.is_file():
            files['catalog/' + f.relative_to(ROOT / 'catalog').as_posix()] = f
    with zipfile.ZipFile(zip_path, 'w', zipfile.ZIP_DEFLATED) as z:
        for name, f in files.items():
            info = zipfile.ZipInfo(prefix + name, (1980, 1, 1, 0, 0, 0))
            info.create_system = 3
            info.external_attr = (0o100755 if name.endswith('.so') else 0o100644) << 16
            z.writestr(info, f.read_bytes(), compress_type=zipfile.ZIP_DEFLATED)
    receipt = {'app': 'BMW Diagnostics', 'version': version, 'state': 'BUILD_ONLY_NOT_VEHICLE_VALIDATED',
               'so_sha256': sha(so), 'files': len(files)}
    (ROOT / 'out/receipt.json').write_text(json.dumps(receipt, indent=2) + '\n')
    print('Package:', zip_path, receipt)


if __name__ == '__main__':
    sys.exit(main())
