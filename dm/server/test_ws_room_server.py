#!/usr/bin/env python3
# The online play relay's protocol, checked against a running server (the Cloudflare Worker under `wrangler dev`, or a deployed one) or, with no argument, against
# ws_room_server.py started here. Standard library only.
#   python3 test_ws_room_server.py [http://127.0.0.1:8787 | https://<name>.workers.dev]
import base64, json, os, socket, struct, subprocess, sys, time, urllib.request

def http(base, method, path, body=None):
    req = urllib.request.Request(base + path, method=method, data=json.dumps(body).encode() if body is not None else None, headers={'Content-Type': 'application/json', 'User-Agent': 'nx-online'})   # (Cloudflare refuses Python's own User-Agent: error 1010)
    try:
        with urllib.request.urlopen(req, timeout=10) as r: return r.status, json.loads(r.read() or b'null')
    except urllib.error.HTTPError as e: return e.code, None

class Client:   # a WebSocket client, as the app's (OnlineBridge.java): masked frames, text JSON and binary datagrams
    def __init__(self, base, code):
        tls = base.startswith('https://'); hp = base.split('//')[1]; host, port = (hp.split(':') + [None])[:2]; port = int(port or (443 if tls else 80))
        self.s = socket.create_connection((host, port), 10)
        if tls: import ssl; self.s = ssl.create_default_context().wrap_socket(self.s, server_hostname=host)   # (a deployed Worker: https://<name>.workers.dev)
        self.s.settimeout(5)
        key = base64.b64encode(os.urandom(16)).decode()
        self.s.sendall(f'GET /room/{code} HTTP/1.1\r\nHost: {host if port in (80, 443) else f'{host}:{port}'}\r\nUser-Agent: nx-online\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n'.encode())
        h = b''
        while b'\r\n\r\n' not in h: h += self.s.recv(1)
        self.status = int(h.split(b' ')[1]); self.buf = b''
    def send(self, op, data):
        m = os.urandom(4); n = len(data)
        hdr = bytes([0x80 | op]) + (bytes([0x80 | n]) if n < 126 else bytes([0x80 | 126]) + struct.pack('>H', n))
        self.s.sendall(hdr + m + bytes(b ^ m[i & 3] for i, b in enumerate(data)))
    def text(self, v): self.send(1, json.dumps(v).encode() if not isinstance(v, str) else v.encode())
    def dgram(self, to, d): self.send(2, struct.pack('>I', to) + d)
    def _n(self, n):
        while len(self.buf) < n:
            d = self.s.recv(65536)
            if not d: raise EOFError
            self.buf += d
        r, self.buf = self.buf[:n], self.buf[n:]; return r
    def recv(self, timeout=5):   # (op, data); None on a timeout
        self.s.settimeout(timeout)
        try:
            b0, b1 = self._n(2); n = b1 & 0x7F
            if n == 126: n = struct.unpack('>H', self._n(2))[0]
            elif n == 127: n = struct.unpack('>Q', self._n(8))[0]
            return b0 & 0x0F, self._n(n)
        except socket.timeout: return None
    def event(self, timeout=5):   # the next text message, parsed (binary ones skipped)
        end = time.time() + timeout
        while time.time() < end:
            m = self.recv(max(0.05, end - time.time()))
            if m is None: return None
            if m[0] == 1: return json.loads(m[1])
            if m[0] == 8: return {'t': 'closed'}
        return None
    def datagram(self, timeout=3):
        end = time.time() + timeout
        while time.time() < end:
            m = self.recv(max(0.05, end - time.time()))
            if m is None: return None
            if m[0] == 2: return struct.unpack('>I', m[1][:4])[0], m[1][4:]
        return None
    def drop(self): self.s.close()

def zald(kind, body=b''): return b'ZALD' + struct.pack('<IBBH', 0x1234, kind, 0, len(body)) + body

def main():
    ok = fails = 0
    def check(what, cond):
        nonlocal ok, fails
        print(('ok    ' if cond else 'FAIL  ') + what); ok += bool(cond); fails += not cond
    base, proc = (sys.argv[1].rstrip('/') if len(sys.argv) > 1 else None), None
    if not base:
        port = 18000 + os.getpid() % 1000; base = f'http://127.0.0.1:{port}'
        proc = subprocess.Popen([sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'ws_room_server.py'), str(port)], stdout=subprocess.DEVNULL)
        for _ in range(50):
            try: socket.create_connection(('127.0.0.1', port), 1).close(); break
            except OSError: time.sleep(0.1)
    try:
        st, v = http(base, 'GET', '/'); check('the service answers', st == 200 and v.get('service') == 'nx-online')
        st, v = http(base, 'POST', '/rooms', {'name': 'Raid night', 'game': 'paldea', 'version': '4.0.0', 'password': 'pikachu', 'public': True}); code = (v or {}).get('code', '')
        check('a room is made', st == 200 and len(code) == 6)
        st, v = http(base, 'POST', '/rooms', {'name': 'Hidden', 'game': 'paldea', 'version': '4.0.0', 'public': False}); hidden = (v or {}).get('code', '')
        check('an empty room is not listed', not any(r['code'] == code for r in http(base, 'GET', '/rooms?game=paldea')[1]))
        st, v = http(base, 'GET', '/room/' + code); check('room info', st == 200 and v['name'] == 'Raid night' and v['password'] is True and v['players'] == 0)
        check('no such room: 404', http(base, 'GET', '/room/ZZZZZZ')[0] == 404)
        bad = Client(base, code); bad.text({'t': 'hello', 'v': 1, 'name': 'x', 'game': 'paldea', 'version': '4.0.0', 'password': 'nope', 'sid': 'bad'})
        check('a wrong password is refused', (bad.event() or {}).get('code') == 'password')
        bad = Client(base, code); bad.text({'t': 'hello', 'v': 1, 'name': 'x', 'game': 'galar', 'version': '1.3.2', 'password': 'pikachu', 'sid': 'bad2'})
        check('another game is refused', (bad.event() or {}).get('code') == 'game')
        a = Client(base, code); a.text({'t': 'hello', 'v': 1, 'name': 'Ana', 'game': 'Paldea', 'version': '4.0.0', 'password': 'pikachu', 'sid': 'sid-a'}); w = a.event()
        check('the first player is welcomed', w and w['t'] == 'welcome' and w['id'] >= 1 and len(w['members']) == 1 and not w['resumed']); ida = w['id']
        time.sleep(0.3); rooms = http(base, 'GET', '/rooms?game=paldea')[1]
        check('the room is listed for its game', any(r['code'] == code and r['players'] == 1 and r['password'] and r['version'] == '4.0.0' for r in rooms))
        check('not for another game', not any(r['code'] == code for r in http(base, 'GET', '/rooms?game=galar')[1]))
        b = Client(base, code); b.text({'t': 'hello', 'v': 1, 'name': 'Ben', 'game': 'paldea', 'version': '4.0.1', 'password': 'pikachu', 'sid': 'sid-b'}); w = b.event(); idb = w['id']
        check('a second player sees both', w['t'] == 'welcome' and [m['name'] for m in w['members']] == ['Ana', 'Ben'])
        e = a.event(); check('the first hears the join', e and e['t'] == 'join' and e['member']['name'] == 'Ben' and e['member']['version'] == '4.0.1')
        a.dgram(idb, zald(1, b'x' * 0x480)); d = b.datagram(); check('a datagram to one player arrives, with its sender', d and d[0] == ida and d[1][:4] == b'ZALD' and len(d[1]) == 12 + 0x480)
        b.dgram(0xFFFFFFFF, zald(9)); d = a.datagram(); check('a datagram to everyone arrives', d and d[0] == idb and d[1][8] == 9)
        a.dgram(idb, b'NOPE' + bytes(20)); check('anything but local play is dropped', b.datagram(1) is None)
        a.text('{"t":"ping"}'); check('ping → pong', (a.event() or {}).get('t') == 'pong')
        b.drop(); e = a.event(); check('a dropped player is away', e and e['t'] == 'state' and e['id'] == idb and e['away'])
        b = Client(base, code); b.text({'t': 'hello', 'v': 1, 'name': 'Ben', 'game': 'paldea', 'version': '4.0.1', 'password': 'pikachu', 'sid': 'sid-b'}); w = b.event()
        check('and back with the same id', w and w['resumed'] and w['id'] == idb)
        e = a.event(); check('the others see it back', e and e['t'] == 'state' and e['id'] == idb and not e['away'])
        a.dgram(idb, zald(8, b'data')); d = b.datagram(); check('data flows again', d and d[1][12:] == b'data')
        more = []
        for i in range(6):
            c = Client(base, code); c.text({'t': 'hello', 'v': 1, 'name': f'P{i}', 'game': 'paldea', 'version': '4.0.0', 'password': 'pikachu', 'sid': f's{i}'}); more.append(c)
            check(f'player {i + 3} joins', (c.event() or {}).get('t') == 'welcome')
        x = Client(base, code); x.text({'t': 'hello', 'v': 1, 'name': 'Ninth', 'game': 'paldea', 'version': '4.0.0', 'password': 'pikachu', 'sid': 's9'})
        check('the ninth is refused: full', (x.event() or {}).get('code') == 'full')
        time.sleep(0.3); check('a full room is not listed', not any(r['code'] == code for r in http(base, 'GET', '/rooms?game=paldea')[1]))
        for c in more: c.text({'t': 'bye'})
        b.text({'t': 'bye'}); time.sleep(0.5)
        leaves = []
        while (e := a.event(1)) is not None:
            if e['t'] == 'leave': leaves.append(e['id'])
        check('"bye": the others hear them leave at once', idb in leaves and len(leaves) == 7)
        c = Client(base, hidden); c.text({'t': 'hello', 'v': 1, 'name': 'H', 'game': 'paldea', 'version': '4.0.0', 'sid': 'h'}); c.event(); time.sleep(0.3)
        check('a private room is never listed', not any(r['code'] == hidden for r in http(base, 'GET', '/rooms?game=paldea')[1]))
        a.text({'t': 'bye'}); c.text({'t': 'bye'}); time.sleep(0.5)
        check('an empty room is closed', http(base, 'GET', '/room/' + code)[0] == 404 and http(base, 'GET', '/room/' + hidden)[0] == 404)
    finally:
        if proc: proc.terminate()
    print(f'{ok} passed, {fails} failed'); return 1 if fails else 0

if __name__ == '__main__': sys.exit(main())
