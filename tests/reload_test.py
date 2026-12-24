"""Reload, trial and restart of a running usrp-rc, first at its socket, then with the editor
in usrp-crx on a terminal. Run from the repo root: reload_test.py USRP-RC USRP-CRX"""
import fcntl, os, pty, re, select, shutil, signal, socket, struct, subprocess, sys, tempfile, termios, time

RC, CRX = sys.argv[1:3]
failed = 0


def check(ok, what, detail=''):
    global failed
    failed += not ok
    print(f'  {"ok  " if ok else "FAIL"} - {what}' + ('' if ok else f'\n{detail}'))


def port():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.bind(('127.0.0.1', 0))
        return s.getsockname()[1]


D = tempfile.mkdtemp(prefix='reload_test.')
C, SOCK = D + '/t.conf', D + '/crx.sock'
P1, P2, P3 = port(), port(), port()
BASE = f'''callsign = W1XYZ
[link]
enabled = false
[mmdvm]
local_port = {P1}
rpt_port = {P3}
[stats]
file = {D}/stats
[state]
file = {D}/state
[crx]
socket = {SOCK}
[events]
impolite_id = cw1
mandatory_ids = cw1
[messages]
cw1 = cw: {{call}}
[macros]
net = hang=9
[schedule]
now = daily 00:00-23:59 net
'''


def write(text):
    with open(C, 'w') as f:
        f.write(text)


def bound(p, t=0):
    """Is the port open, within t seconds?"""
    end = time.time() + t
    while True:
        with open('/proc/net/udp') as f:
            if any(l.split()[1].endswith(f':{p:04X}') for l in f):
                return True
        if time.time() >= end:
            return False
        time.sleep(.05)


class Session:
    """The client's end of the socket."""
    def __init__(self):
        for _ in range(100):
            self.s = socket.socket(socket.AF_UNIX)
            try:
                self.s.connect(SOCK)
                if '@live' in self.until('@live'):
                    break   # not the one that stops for a restart
            except OSError:
                pass
            self.s.close()
            time.sleep(.05)

    def until(self, pat, t=6):
        buf, end = '', time.time() + t
        while time.time() < end and not re.search(pat, buf):
            self.s.settimeout(max(.01, end - time.time()))
            try:
                d = self.s.recv(65536).decode()
            except (TimeoutError, ConnectionResetError):
                break
            if not d:
                return buf + '<EOF>'
            buf += d
        return buf

    def ask(self, line, pat='@reload .*\n', t=6):
        self.s.sendall(line.encode())
        return self.until(pat, t)

    def attempt(self, text, seconds, pat='@reload .*\n'):
        return self.ask(f'@try {seconds} {len(text)}\n{text}', pat)


class Terminal:
    """usrp-crx on a terminal of 40 x 100, with as much of a screen as it uses."""
    R, C = 40, 100

    def __init__(self):
        self.scr = [[' '] * self.C for _ in range(self.R)]
        self.r = self.c = self.top = 0
        self.rev, self.revs = False, set()   # reverse video: now, and the cells written in it
        self.bot, self.rest, self.status = self.R - 1, b'', None
        self.pid, self.fd = pty.fork()
        if self.pid == 0:
            time.sleep(.05)
            os.execvpe(CRX, [CRX, '-s', SOCK, '-f', C], dict(os.environ, TERM='xterm', HOME=D))
        fcntl.ioctl(self.fd, termios.TIOCSWINSZ, struct.pack('4H', self.R, self.C, 0, 0))

    def feed(self, data):
        data = self.rest + data
        cut = re.search(rb'\x1b(\[[?0-9;]*)?$', data)
        self.rest = data[cut.start():] if cut else b''
        text = (data[:cut.start()] if cut else data).decode('utf-8', 'replace')
        for m in re.finditer(r'\x1b\[([?0-9;]*)([@-~])|\x1b.|([\s\S])', text):
            args, k, ch = m.groups()
            a = [int(x or 0) for x in args.split(';')] if args and '?' not in args else [0]
            if k == 'H':
                self.r, self.c = max(a[0], 1) - 1, (max(a[1], 1) if len(a) > 1 else 1) - 1
            elif k == 'm':
                self.rev = a[-1] == 7 or (self.rev and a[-1] not in (0, 27))
            elif k == 'r':
                self.top, self.bot = max(a[0], 1) - 1, (a[1] if len(a) > 1 else self.R) - 1
            elif k == 'K':
                self.scr[self.r][0 if a[0] == 2 else self.c:] = [' '] * (self.C - (0 if a[0] == 2 else self.c))
            elif k == 'J':
                self.scr = [[' '] * self.C for _ in range(self.R)]
            elif ch == '\n' and self.r == self.bot:
                del self.scr[self.top]
                self.scr.insert(self.bot, [' '] * self.C)
            elif ch == '\n':
                self.r += 1
            elif ch and ch >= ' ' and self.c < self.C:
                self.scr[self.r][self.c] = ch
                if self.rev:
                    self.revs.add((self.r, self.c))
                self.c += 1

    def text(self):
        return '\n'.join(''.join(r).rstrip() for r in self.scr)

    def until(self, pat, t=6):
        """Waits until the screen has pat."""
        end = time.time() + t
        while time.time() < end:
            if re.search(pat, self.text()):
                return True
            if select.select([self.fd], [], [], .05)[0]:
                try:
                    self.feed(os.read(self.fd, 65536))
                except OSError:
                    self.status = os.waitpid(self.pid, 0)[1]
                    return False
        return False

    def type(self, keys, pat, what, t=6):
        os.write(self.fd, keys.encode())
        check(self.until(pat, t), what, self.text())


write(BASE)
with open(D + '/log', 'w') as log:
    p = subprocess.Popen([RC, C], stderr=log)
try:
    # ── at the socket ──
    s = Session()
    write(BASE.replace('hang=9', 'hang=8') + 'extra = once daily 03:00 net\n')
    r = s.ask('@reload\n')
    check('@reload ok\n' in r, 'a reload', r)
    write(BASE.replace('{call}', '{cal}'))
    r = s.ask('@reload\n')
    check('@reload fail' in r and '@error' in r, 'a file with an error is refused', r)
    write(BASE.replace(str(P1), str(P2)))
    r = s.ask('@reload\n')
    check('@reload ok mmdvm.local_port\n' in r, 'a setting that waits for a restart is named', r)
    write(BASE.split('[schedule]')[0])
    os.kill(p.pid, signal.SIGUSR1)
    r = s.until("'now' closed.*\n[\\s\\S]*reload: DONE[\\s\\S]*@reload ok")
    check('reload: DONE' in r and 'closed' in r, 'by signal: a window that is gone closes', r)
    r = s.ask('@revert\n')
    check('@reload fail' in r, 'nothing on trial to revert', r)

    write(BASE)
    s.ask('@reload\n')
    r = s.attempt(BASE.replace('hang=9', 'hang=7'), 10)
    check('@reload ok\n' in r, 'a trial', r)
    began = time.time()
    r = s.until('@trial 0', 13)
    check('@trial 0' in r and 9 < time.time() - began < 12, 'it ends by itself', r)

    r = s.attempt(BASE.replace(str(P1), str(P2)), 60, 'NEVER')
    check('<EOF>' in r, 'a trial that needs a restart', r)
    s = Session()
    check(p.poll() is None and bound(P2, 5) and not bound(P1), 'the same process, with the new port')
    s.ask('@revert\n', 'NEVER')
    s = Session()
    check(p.poll() is None and bound(P1, 5) and not bound(P2), 'revert: the old port')
    s.attempt(BASE.replace(str(P1), str(P2)), 60, 'NEVER')
    s = Session()
    p.kill()
    p.wait()
    with open(D + '/log', 'a') as log:
        p = subprocess.Popen([RC, C], stderr=log)
    s = Session()
    s.ask('@restart\n', 'NEVER')   # to the end of the connection: it is on its way down
    p.terminate()
    try:
        stopped = p.wait(3) in (0, -signal.SIGTERM)
    except subprocess.TimeoutExpired:
        stopped = False
        p.kill()
        p.wait()
    check(stopped, 'a stop during a restart stops it')
    with open(D + '/log', 'a') as log:
        p = subprocess.Popen([RC, C], stderr=log)
    s = Session()
    check(open(C).read() == BASE and bound(P1), 'after a crash in a trial, the file operates')
    s.s.close()

    # ── link= of an open window ──
    P4, P5 = port(), port()
    LINK = BASE.replace('enabled = false', f'enabled = true\nremote_host = 127.0.0.1\nremote_port = {P4}\n'
                        f'local_port = {P5}').replace('hang=9', 'link=off')
    write(LINK)
    s = Session()
    s.ask('@restart\n', 'NEVER')
    s = Session()
    check('link=OFF' in s.until('link=OFF'), 'an open window sets link=')
    write(LINK.replace('link=off', 'hang=9'))
    r = s.ask('@reload\n') + s.until('link=TX', 2)
    check('link=TX' in r, 'link= is gone from its macro: the link goes back', r)
    TWO = LINK.replace('net = link=off', 'net = link=off\nother = link=rx') + 'late = daily 00:00-23:59 other\n'
    write(TWO)
    r = s.ask('@reload\n') + s.until('link=RX', 2)
    check('link=RX' in r, 'a second window sets link=', r)
    write(TWO.replace('now = daily 00:00-23:59 net\n', ''))
    r = s.ask('@reload\n') + s.until('NEVER', 1)
    check('link=TX' not in r.split('@status')[-1], 'one of two windows is gone: link= of the other stays', r)
    s.s.close()
    write(BASE)
    s = Session()
    s.ask('@restart\n', 'NEVER')
    Session().s.close()

    # ── with the editor ──
    t = Terminal()
    check(t.until('crx: .* CONNECTED'), 'usrp-crx connects', t.text())
    t.type('config\r', r'config> *$', 'the word config')
    check(t.until(r'Defaults: Hidden\n'), 'the status line: defaults hidden', t.text())
    t.type('defaults\r', r'Defaults: Displayed\n', 'the status line: defaults displayed')
    below = {(r, c) for r, c in t.revs if r >= t.R - 4}   # the menu is above
    check(below == {(t.R - 3, c) for c in range(t.C - len('Displayed'), t.C)},
          '... with only that word in reverse below the menu', sorted(below))
    t.type('defaults\r', r'Defaults: Hidden\n', '... and hidden again')
    t.type('messages\radd hi\rvoice: HELL\t', r' hi = voice: HELLO *$', 'Tab completes a voice word')
    t.type('THERE', r'HELLO THERE$', 'more is typed')
    os.kill(p.pid, signal.SIGUSR1)
    s = Session()
    check('reload: DONE for a signal' in s.until('NEVER', 1), 'a reload from elsewhere')
    s.s.close()
    check(not t.until(r' hi = *$', .5) and t.until(r'HELLO THERE$', 1), '... leaves what is typed', t.text())
    t.type('\x17', r'HELLO *$', 'Ctrl+W')
    t.type('\r', r'config messages\*> *$', 'a new message')
    t.type('commit\r', r' comment: *$', 'commit asks for a comment')
    t.type('one\r', r'saved, and in use[\s\S]*config messages> *$', 'committed')
    check('hi  = voice: HELLO\n[macros]' in open(C).read() and len(os.listdir(D + '/versions')) == 1,
          'the file, and the version before', open(C).read())
    t.type('mmdvm\rlocal_port\r', r' local_port = \d+ *$', 'edit a port')
    t.type(f'\x15{P2}\rcommit confirmed 60\r\r', r'ON TRIAL for 60 s[\s\S]*config\(TRIAL \d:\d\d\) mmdvm\*> *$',
           'on trial, across the restart')
    check(bound(P2, 5) and str(P2) not in open(C).read(), 'the new port operates, and the file is as it was')
    t.type('crx\r', r'ON TRIAL, \d+ s to confirm[\s\S]*crx> *$', 'the word crx')
    t.type('config\rcommit\r\r', r'saved, and in use[\s\S]*config mmdvm> *$', 'confirmed')
    check(bound(P2) and str(P2) in open(C).read(), 'the new port is in the file')
    t.type('rollback 1\r', r'version 1 is loaded[\s\S]*config mmdvm\*> *$', 'rollback')
    t.type('exit\r', r'lose the changes\? y/n *$', 'exit asks')
    os.write(t.fd, b'y')
    os.write(t.fd, b'\r')
    t.until('NEVER', 3)
    check(t.status == 0, 'usrp-crx stops')
finally:
    p.terminate()
    p.wait()
    if failed:
        print(open(D + '/log').read())
    shutil.rmtree(D)
print(f'\n==== reload_test: {failed} check(s) FAILED ====' if failed else '\n==== reload_test: all checks passed ====')
sys.exit(failed != 0)
