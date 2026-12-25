"""Whole diagnosis against a simulated F10 (registry without F7, UDS units behind FA)
with the faults a car produces, through the real shared diagnosis service (cfwdiagd)."""
import os
import shutil
import socket
import subprocess
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LISTED = (0x10, 0x36, 0x60, 0x63, 0xF0, 0xF2, 0xFA)
SDK = Path(os.environ.get('CFW_SDK', ROOT.parent / 'cic-plugin-framework/out/sdk')).resolve()
SOURCES = ['tests/link_driver.c', 'tests/fake_cfw.c', 'src/main.c', 'src/app.c', 'src/catalog.c', 'src/proto.c', 'src/transport.c',
           'third_party/cfw-diag/client.c', 'third_party/cfw-diag/moip.c']


def units():
    """Ten UDS addresses of the F10 catalog, the engine included."""
    found = {}
    for line in (ROOT / 'catalog/ecus.tsv').read_text(encoding='utf-8').splitlines():
        f = line.split('\t')
        if f[0] == 'F10' and f[1] == 'UDS':
            found.setdefault(int(f[2], 16), int(f[4], 16) if f[4] != '*' else 0)
    keep = [0x12] + [a for a in sorted(found) if a not in (0x12, 0xDF, 0xEF)][:9]
    return {a: found[a] for a in keep}


UNITS = units()


def frame(tester, op, data):
    n = 12 + len(data)
    return bytes([n >> 8, n & 255, 2, 0xDB, 0, 0, 6, tester, 0, 0x50, op, 0]) + data


def registry(change, body):
    n = 12 + len(body) + (0 if change == 4 else 1)
    head = bytes([n >> 8, n & 255, 2, 0xDB, 0, 0, 2, 0, 10, 1 if change == 4 else 0, 12, 0])
    return head + (b'' if change == 4 else bytes([change])) + body


class Car:
    def __init__(self, fault):
        self.fault, self.requests, self.sessions, self.dropped, self.sent = fault, 0, 0, 0, []
        self.s = socket.socket()
        self.s.bind(('127.0.0.1', 0))
        self.port = self.s.getsockname()[1]
        self.s.listen(8)
        threading.Thread(target=self.accept, daemon=True).start()

    def accept(self):
        try:
            while True:
                threading.Thread(target=self.client, args=(self.s.accept()[0],), daemon=True).start()
        except OSError:
            pass

    @staticmethod
    def read(c):
        b = b''
        while len(b) < 4 or len(b) < (b[0] << 8 | b[1]):
            d = c.recv((4 if len(b) < 4 else b[0] << 8 | b[1]) - len(b))
            if not d:
                raise OSError
            b += d
        return b

    def answer(self, t, ecu, req):
        ident = UNITS.get(ecu)
        if ident is None:
            return []
        if req == b'\x22\xf1\x50':
            return [frame(t, 12, bytes([ecu, t]) + b'\x62\xf1\x50' + ident.to_bytes(3, 'big'))]
        if req[:2] == b'\x19\x02':
            dtc = b'\x59\x02\xff' + b'\x12\x34\x56\x2c' * (300 if self.fault == 'long' and ecu != 0x12 else 1)
            if self.fault == 'untested':        # F10, 2026-12-22: 1518 "faults", most units showing 127
                known = [bytes([1, i >> 8, i & 255, 0x50]) for i in range(300)]
                known[3:3] = [b'\x12\x34\x56\x2f']
                known = [d for d in known if d[3] & req[2]] if ecu != 0x12 else known[:60]   # 12 ignores the mask
                dtc = b'\x59\x02\xff' + b''.join(known)
            return [frame(t, 12, bytes([ecu, t]) + dtc)]
        return [frame(t, 12, bytes([ecu, t, 0x7F, req[0], 0x11]))]

    def client(self, c):
        try:
            if self.fault == 'gone':
                c.close()
                return
            self.read(c); self.read(c)
            c.sendall(bytes([0, 8, 6, 0xDB, 0, 1, 0, 2, 0, 4, 3, 4]) +
                      registry(4, b''.join(bytes([0, 0, 6, i]) for i in LISTED)))
            t = self.read(c)[6]
            self.sessions += 1
            if self.fault == 'withdraw' and self.sessions > 1:
                c.sendall(registry(1, b''))              # the previous session of this client goes away
            while True:
                r = self.read(c)
                ecu, req = r[13], r[14:]
                if t != 0xFA:
                    continue
                self.requests += 1
                self.sent.append((ecu, req))
                if self.fault == 'drop' and self.requests in (12, 20):
                    self.dropped += 1
                    c.close()
                    return
                if self.fault == 'most' and ecu not in (0x12, 0xDF, 0xEF) and ecu == sorted(UNITS)[4] and req[0] == 0x19:
                    c.sendall(frame(t, 0x0F, b'\x20\x00'))
                    continue
                if self.fault == 'registry' and self.requests == 8:
                    c.sendall(registry(2, b'\x00\x00\x06'))
                for e in (UNITS if ecu in (0xDF, 0xEF) else [ecu]):
                    for reply in self.answer(t, e, req):
                        c.sendall(reply)
        except OSError:
            pass
        c.close()


def free_port():
    with socket.socket() as s:
        s.bind(('127.0.0.1', 0))
        return s.getsockname()[1]


def diagnose(fault, driver, service, env):
    car = Car(fault)
    port = str(free_port())
    broker = subprocess.Popen([str(service), '-p', str(car.port), '-l', port], env=env)
    try:
        time.sleep(0.5)
        out = subprocess.run([str(driver)], cwd=ROOT, env=dict(env, BD_TEST_PORT=port), capture_output=True, text=True,
                             encoding='utf-8', errors='replace', timeout=200).stdout
    finally:
        broker.kill()
        broker.wait()
        car.s.close()
    return car, out


def main():
    gcc = shutil.which('gcc')
    env = dict(os.environ, PATH=str(Path(gcc).parent) + os.pathsep + os.environ['PATH'])
    ext = '.exe' if os.name == 'nt' else ''
    exe, service = ROOT / 'out' / ('link_driver' + ext), ROOT / 'out' / ('cfwdiagd' + ext)
    lib = ROOT / 'third_party/cfw-diag'
    for sources, target, define in ((SOURCES, exe, ['-DBD_TEST_PORT']),
                                    ([str(lib / 'diagd.c'), str(lib / 'moip.c')], service, [])):
        subprocess.check_call(['gcc', '-Isrc', '-Ithird_party/cfw-diag', '-isystem', str(SDK / 'include'), '-DLV_CONF_INCLUDE_SIMPLE', '-std=gnu99', '-Wall', '-Wextra', '-pthread', *define,
                               *sources, *(['-lws2_32'] if os.name == 'nt' else []), '-o', str(target)], cwd=ROOT)
    failed = 0
    faults = ('none', 'withdraw', 'drop', 'most', 'long', 'registry', 'untested', 'gone')
    with ThreadPoolExecutor(len(faults)) as pool:
        results = list(pool.map(lambda f: diagnose(f, exe, service, env), faults))
    for fault, (car, out) in zip(faults, results):
        rows = [l[4:] for l in out.splitlines() if l.startswith('ROW (')]
        unread = [l for l in rows if l.startswith('(?)')]
        if fault == 'gone':                          # the CIC's service never answers: said, not waited for
            ok = 'Diagnosis service unavailable (E1)' in out and not rows
        else:
            ok = len(rows) == len(UNITS) and len(unread) == (1 if fault == 'most' else 0)
            many = [l for l in rows if l.startswith('(127+)')]
            ok = ok and len(many) == (len(UNITS) - 1 if fault == 'long' else 0)
            ok = ok and (fault in ('most', 'long') or all(l.startswith('(1) ') for l in rows))
            ok = ok and (fault != 'most' or 'MOST error 20' in out) and (fault != 'drop' or car.dropped == 2)
        print('%-9s units=%d/%d unread=%d sessions=%d %s' % (fault, len(rows), len(UNITS), len(unread), car.sessions,
                                                           'OK' if ok else 'FAIL'))
        if not ok:
            failed += 1
            print('\n'.join('    ' + l for l in out.splitlines()[:14]))
    print('test_link', 'FAILED' if failed else 'OK')
    return 1 if failed else 0


if __name__ == '__main__':
    raise SystemExit(main())
