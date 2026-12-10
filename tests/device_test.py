#!/usr/bin/env python3
"""Network-server test on a real device over Wi-Fi. Changes no settings and writes no firmware.

    python3 tests/device_test.py 192.168.4.1                 # answers, bad requests: about a minute
    python3 tests/device_test.py 192.168.4.1 --load 60       # plus 60 minutes of load: pages and live streams

The load must end with no restart, no crash report and no lost answers once it stops. Only the standard library is used.
"""
import argparse, base64, hmac, json, os, socket, struct, sys, threading, time, urllib.error, urllib.request

ap = argparse.ArgumentParser()
ap.add_argument('host')
ap.add_argument('--load', type=float, default=0, metavar='MIN')
ap.add_argument('--pages', type=int, default=1, help='page downloads at a time')
ap.add_argument('--streams', type=int, default=2, help='open live streams')
ap.add_argument('--password', default='', help='of the KAMERTON network; needed through another Wi-Fi')
A = ap.parse_args()
URL, fails, cookie = 'http://' + A.host, 0, ''


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *a):
        return None


opener = urllib.request.build_opener(urllib.request.ProxyHandler({}), NoRedirect)


def req(path, data=None, timeout=20):
    r = urllib.request.Request(URL + path, data=data, headers={'Content-Type': 'application/json', 'X-Kamerton': '1', 'Cookie': cookie})
    try:
        with opener.open(r, timeout=timeout) as a:
            return a.status, a.read(), a.headers
    except urllib.error.HTTPError as e:
        return e.code, e.read(), e.headers


def protected():
    print('== without the password only the measurements')
    if req('/api/auth')[0] != 200 or json.loads(req('/api/auth')[1])['ok']:
        return print('skip: an old firmware, or in the own network')
    for p, d in (('/api/wifi', None), ('/api/log', None), ('/api/screen.bmp', None), ('/api/config', b'{}'), ('/api/control', b'{}'),
                 ('/api/wifi', b'[]'), ('/api/reboot', b'{}'), ('/api/ota', b'\xe9' * 1000)):
        check(('POST ' if d else 'GET ') + p, req(p, d)[0] == 401)
    c = req('/api/state')[1].decode() + req('/api/config')[1].decode()
    check('no secrets in the open answers', 'device_key' not in c and 'ap_pass' not in c)
    if not A.password:
        sys.exit('the rest needs --password (it is on the device screen)')
    mac = hmac.new(A.password.encode(), ('kamerton:' + json.loads(req('/api/auth')[1])['nonce']).encode(), 'sha256').hexdigest()
    c, b, h = req('/api/login', json.dumps({'mac': mac}).encode())
    check('login', c == 200, b)
    global cookie
    cookie = (h['Set-Cookie'] or '').split(';')[0]
    check('logged in', json.loads(req('/api/auth')[1])['ok'])


def state():
    for i in range(10):
        try:
            s = json.loads(req('/api/state')[1])
            s['uptime']
            return s
        except Exception:
            time.sleep(3)
    sys.exit('FAIL the device does not answer')


def check(name, ok, got=''):
    global fails
    print(('ok   ' if ok else 'FAIL ') + name, got if not ok else '', flush=True)
    fails += not ok


class Stream(threading.Thread):
    """A WebSocket client, like an open page. Reconnects like the page does."""
    def __init__(self):
        super().__init__(daemon=True)
        self.packets = self.drops = 0
        self.stop = False

    def recv(self, s, n):
        b = b''
        while len(b) < n:
            c = s.recv(n - len(b))
            if not c:
                raise OSError('closed')
            b += c
        return b

    def run(self):
        while not self.stop:
            try:
                with socket.create_connection((A.host, 80), 10) as s:
                    key = base64.b64encode(os.urandom(16)).decode()
                    s.sendall(f'GET /ws HTTP/1.1\r\nHost: {A.host}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
                              f'Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n'.encode())
                    h = b''
                    while b'\r\n\r\n' not in h:
                        h += self.recv(s, 1)
                    if b' 101 ' not in h:
                        raise OSError('refused')
                    m = os.urandom(4)
                    s.sendall(bytes([0x81, 0x80 | 5]) + m + bytes(c ^ m[i % 4] for i, c in enumerate(b'spec1')))
                    s.settimeout(60)
                    while not self.stop:
                        _, n = self.recv(s, 2)
                        n &= 127
                        n = struct.unpack('>H', self.recv(s, 2))[0] if n == 126 else struct.unpack('>Q', self.recv(s, 8))[0] if n == 127 else n
                        self.recv(s, n)
                        self.packets += 1
            except OSError:
                if not self.stop:
                    self.drops += 1
                    time.sleep(2)


def answers():
    print('== answers')
    for p, t in (('/', 'text/html'), ('/i18n.js', 'javascript'), ('/uplot.js', 'javascript'), ('/uplot.css', 'css'), ('/icon.png', 'image/png'),
                 ('/manifest.json', 'json'), ('/api/state', 'json')):
        c, b, h = req(p)
        check(p, c == 200 and len(b) > 50 and t in h['Content-Type'], (c, len(b)))
    c, b, h = req('/no-such-page')
    check('an unknown address leads to the page (captive portal)', c == 302 and h['Location'].startswith('http://'), c)
    print('== bad requests are refused, the device lives on')
    for name, p, d in (('broken JSON in the settings', '/api/config', b'{"sensor":'), ('too big settings', '/api/config', b'x' * 2049),
                       ('not a list of networks', '/api/wifi', b'{}'), ('unknown command', '/api/control', b'{"action":"nope"}'),
                       ('broken background', '/api/background', b'B\x03\xff\xff' + b'\0' * 20),
                       ('a tiny file as firmware', '/api/ota', b'\xe9' * 1000)):
        try:
            c = req(p, d)[0]
        except OSError:      # the device may close while the rest is still being sent
            c = 'closed'
        check(name, c in (400, 403, 'closed'), c)
    for name, raw in (('garbage instead of HTTP', os.urandom(400)), ('a request cut off half-way', b'POST /api/config HTTP/1.1\r\nHost: x\r\nContent-Length: 500\r\n\r\n{'),
                      ('a very long address', b'GET /' + b'a' * 3000 + b' HTTP/1.1\r\nHost: x\r\n\r\n')):
        with socket.create_connection((A.host, 80), 10) as s:
            s.sendall(raw)
        check(name + ': still answers', state()['uptime'] > 0)


def load(minutes):
    print(f'== load: {minutes:g} min, {A.streams} live streams, {A.pages} page loads at a time')
    req('/api/control', b'{"action":"func","seconds":0}')   # the vibration mode: live streams run
    streams = [Stream() for _ in range(A.streams)]
    [s.start() for s in streams]
    got = {'ok': 0, 'bad': 0}
    end = time.time() + minutes * 60

    def pages():
        while time.time() < end:
            for p in ('/', '/i18n.js', '/uplot.js', '/api/state', '/api/state'):
                try:
                    c, b, _ = req(p, timeout=30)
                    got['ok' if c == 200 and len(b) > 50 else 'bad'] += 1
                except Exception:
                    got['bad'] += 1
            time.sleep(0.5)

    th = [threading.Thread(target=pages, daemon=True) for _ in range(A.pages)]
    [t.start() for t in th]
    last, report = first['uptime'], time.time() + 60
    low = None
    while time.time() < end:
        time.sleep(5)
        try:
            s = json.loads(req('/api/state')[1])
            s['uptime']
        except Exception:      # no answer, or no memory for one just now
            got['bad'] += 1
            continue
        if s['uptime'] < last or s['crash']:
            check('no restart', False, (last, s['uptime'], s['reset'], s['crash']))
        last = s['uptime']
        low = s['heap_min']
        if time.time() > report:
            report += 300
            print(time.strftime('%H:%M:%S'), 'uptime', last, 'heap', s['heap'], 'lowest', low, 'requests', got, 'packets', [x.packets for x in streams], 'reconnects', [x.drops for x in streams], 'battery', s['battery'], flush=True)
    for s in streams:
        s.stop = True
    [t.join(60) for t in th]
    print('requests', got, 'stream packets', [s.packets for s in streams], 'reconnects', [s.drops for s in streams], 'lowest heap', low)
    check('at least 99 % of the requests were answered', got['bad'] <= 0.01 * (got['ok'] + got['bad']), got)
    time.sleep(10)


first = state()
print(first['model'], first['version'], 'uptime', first['uptime'], 's', flush=True)
t0 = time.time()
protected()
answers()
if A.load:
    load(A.load)
s = state()
check('no restart during the test', s['uptime'] >= first['uptime'] + time.time() - t0 - 30, (first['uptime'], s['uptime'], s['reset']))
check('no crash report', not s['crash'], s['crash'])
print('ALL PASSED' if not fails else f'{fails} FAILED')
sys.exit(bool(fails))
