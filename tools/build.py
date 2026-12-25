"""Build app.so with a free SH4 GCC and package it in out/ (never deploys).

  python tools/build.py

CFW SDK 0.12.0 or later: CFW_SDK, default ../cic-plugin-framework/out/sdk. Its docs/apps.md tells how to
get the compiler. The files of catalog/ are installed next to app.so, with the folder in the name.
"""
import hashlib
import importlib.util
import json
import os
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'out'
SDK = Path(os.environ.get('CFW_SDK', ROOT.parent / 'cic-plugin-framework/out/sdk')).resolve()
SOURCES = ['src/main.c', 'src/app.c', 'src/catalog.c', 'src/proto.c', 'src/transport.c']


def compile_app():
    spec = importlib.util.spec_from_file_location('cfw', SDK / 'cfw.py')
    cfw = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(cfw)
    cc = cfw.FreeCompiler([ROOT, SDK])
    OUT.mkdir(exist_ok=True)
    so, script = OUT / 'app.so', OUT / 'app.map'
    script.write_text('{ global: cfw_app_query; local: *; };\n', encoding='ascii', newline='\n')
    cc.run([*cfw.APP_CFLAGS, '-I' + cc.path(ROOT / 'src'),
            '-isystem', cc.path(SDK / 'include-app/libc'), '-isystem', cc.run(['-print-file-name=include']).strip(),
            '-isystem', cc.path(SDK / 'include'), *cfw.APP_LDFLAGS, '-Wl,--version-script,' + cc.path(script),
            *[cc.path(ROOT / s) for s in SOURCES], '-lgcc', '-o', cc.path(so)])
    cfw.check_app(SDK, so)
    return so


def main():
    so = compile_app()
    ini = ROOT / 'packaging/plugin.ini'
    version = dict(l.split('=', 1) for l in ini.read_text().splitlines() if '=' in l)['version']
    files = {'plugin.ini': ini, 'app.so': so, 'LICENSE.md': ROOT / 'LICENSE.md', 'NOTICE.md': ROOT / 'NOTICE.md'}
    for f in sorted((ROOT / 'catalog').rglob('*')):
        if f.is_file():
            files[f.relative_to(ROOT / 'catalog').as_posix().replace('/', '-')] = f
    path = OUT / f'bmw-diagnostics-{version}.zip'
    with zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED) as z:
        for name, f in files.items():
            info = zipfile.ZipInfo('plugins/bmw-diagnostics/' + name, (1980, 1, 1, 0, 0, 0))
            info.create_system = 3
            info.external_attr = (0o100755 if name.endswith('.so') else 0o100644) << 16
            z.writestr(info, f.read_bytes(), compress_type=zipfile.ZIP_DEFLATED)
    receipt = {'app': 'BMW Diagnostics', 'version': version, 'state': 'BUILD_ONLY_NOT_VEHICLE_VALIDATED',
               'so_sha256': hashlib.sha256(so.read_bytes()).hexdigest(), 'so_bytes': so.stat().st_size, 'files': len(files)}
    (OUT / 'receipt.json').write_text(json.dumps(receipt, indent=2) + '\n')
    print('Package:', path, receipt)


if __name__ == '__main__':
    if len(sys.argv) > 1:
        sys.exit(__doc__)
    main()
