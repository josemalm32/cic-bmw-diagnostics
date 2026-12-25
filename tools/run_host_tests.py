"""Build and run the host tests (gcc). Run from anywhere. CFW_SDK as in build.py."""
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SDK = Path(os.environ.get('CFW_SDK', ROOT.parent / 'cic-plugin-framework/out/sdk')).resolve()
INC = ['-Isrc', '-isystem', str(SDK / 'include'), '-DLV_CONF_INCLUDE_SIMPLE', '-std=gnu99', '-Wall', '-Wextra', '-pthread']
TESTS = {
    'test_proto': ['tests/test_proto.c', 'src/proto.c'],
    'test_app': ['tests/test_app.c', 'tests/fake_cfw.c', 'src/app.c', 'src/catalog.c', 'src/proto.c'],
}


def main():
    # Windows: the compiler's own runtime DLLs (pthread) must win over others on PATH.
    import shutil
    gcc = shutil.which('gcc')
    env = dict(os.environ)
    if gcc:
        env['PATH'] = str(Path(gcc).parent) + os.pathsep + env.get('PATH', '')
    out = ROOT / 'out'
    out.mkdir(exist_ok=True)
    for name, sources in TESTS.items():
        exe = out / (name + ('.exe' if os.name == 'nt' else ''))
        subprocess.check_call(['gcc', *INC, *sources, '-o', str(exe)], cwd=ROOT)
        subprocess.check_call([str(exe)], cwd=ROOT, env=env)
    subprocess.check_call([sys.executable, str(ROOT / 'tests/test_link.py')], cwd=ROOT, env=env)


if __name__ == '__main__':
    sys.exit(main())
