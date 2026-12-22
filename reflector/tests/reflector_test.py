"""End-to-end test of usrp-reflector: the real binary on a localhost port, with UDP
sockets standing in for repeaters. Usage: python3 -I reflector_test.py <binary>"""

import os
import socket
import struct
import subprocess
import sys
import tempfile
import time

VOICE, TEXT, PING, OPUS = 0, 2, 3, 7
FAILS = 0


def check(cond, what):
    global FAILS
    print(("  ok   - " if cond else "  FAIL - ") + what)
    if not cond:
        FAILS += 1


def header(seq, keyup, ptype):
    return struct.pack(">4sIIIIIII", b"USRP", seq, 0, keyup, 0, ptype, 0, 0)


def voice(seq, keyup, level=1000):
    return header(seq, keyup, VOICE) + struct.pack("<160h", *([level] * 160))


def ping(*strings):
    return header(0, 0, PING) + b"".join(s.encode() + b"\0" for s in strings)


def free_port():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


class Rpt:
    """A repeater: one socket, sending to the reflector."""

    def __init__(self, refl):
        self.s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.s.bind(("127.0.0.1", 0))
        self.s.settimeout(0.3)
        self.refl = refl

    @property
    def port(self):
        return self.s.getsockname()[1]

    def send(self, pkt):
        self.s.sendto(pkt, self.refl)

    def recv_all(self, wait=0.3):
        got, end = [], time.time() + wait
        while time.time() < end:
            try:
                got.append(self.s.recv(2048))
            except socket.timeout:
                break
        return got

    def register(self, name, passphrase):
        self.send(ping(name, passphrase))
        for pkt in self.recv_all():
            if struct.unpack(">I", pkt[20:24])[0] == PING:
                return pkt[32:].split(b"\0")[0].decode()
        return None


def kinds(pkts):
    """Each packet in order: "SRC name" for a source TEXT packet, else the keyup field
    of an audio packet."""
    out = []
    for p in pkts:
        t = struct.unpack(">I", p[20:24])[0]
        if t == TEXT:
            out.append(p[32:].split(b"\0")[0].decode())
        elif t == VOICE:
            out.append(struct.unpack(">I", p[12:16])[0])
    return out


def audio(pkts):
    """(type, seq, keyup, payload bytes) of each audio packet, in order."""
    out = []
    for p in pkts:
        t = struct.unpack(">I", p[20:24])[0]
        if t in (VOICE, OPUS):
            out.append((t, struct.unpack(">I", p[4:8])[0], struct.unpack(">I", p[12:16])[0], len(p) - 32))
    return out


def keyups(pkts):
    """The keyup field of each audio packet, in order."""
    return [struct.unpack(">I", p[12:16])[0] for p in pkts
            if struct.unpack(">I", p[20:24])[0] == VOICE]


def main():
    binary = sys.argv[1]
    port = free_port()
    static = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    static.bind(("127.0.0.1", 0))
    static.settimeout(0.3)
    conf = tempfile.NamedTemporaryFile("w", suffix=".conf", delete=False)
    conf.write(f"""[reflector]
bind_address = 127.0.0.1
port = {port}

[groups]
k0usy = sunflower
other = tornado pcm
lilac = lilac opus

[repeaters]
asl1 = 127.0.0.1:{static.getsockname()[1]}
""")
    conf.close()
    log = tempfile.TemporaryFile("w+")
    proc = subprocess.Popen([binary, "-c", conf.name], stderr=log, stdout=log)
    time.sleep(0.5)
    refl = ("127.0.0.1", port)

    try:
        print("\n[1] registration")
        a, b, c, x = Rpt(refl), Rpt(refl), Rpt(refl), Rpt(refl)
        check(a.register("k0usy-a", "sunflower") == "REGISTERED", "a repeater with the passphrase is REGISTERED")
        check(b.register("k0usy-b", "sunflower") == "REGISTERED", "a second one in the same group too")
        check(c.register("w1abc", "tornado") == "REGISTERED", "one in another group too")
        check(x.register("intruder", "wrong") == "REJECTED", "a wrong passphrase is REJECTED")
        check(x.register("asl1", "sunflower") == "REJECTED", "the name of a static repeater is REJECTED")
        check(x.register("bad name", "sunflower") == "REJECTED", "a name with a space is REJECTED")

        print("\n[2] audio")
        a.send(voice(0, 1))
        a.send(voice(1, 1))
        a.send(voice(2, 0))
        got_b, got_c = b.recv_all(), c.recv_all()
        got_s = []
        try:
            while True:
                got_s.append(static.recv(2048))
        except socket.timeout:
            pass
        check(keyups(got_b) == [1, 1, 0], "a registered repeater gets the audio (%s)" % keyups(got_b))
        check(kinds(got_b) == ["SRC k0usy-a", 1, 1, "SRC k0usy-a", 0],
              "the talker is named before its first audio and its unkey (%s)" % kinds(got_b))
        check(kinds(got_s) == [1, 1, 0], "the static repeater gets no TEXT (%s)" % kinds(got_s))
        check(keyups(got_c) == [1, 1, 0], "a repeater in another group gets it too")
        check(keyups(got_s) == [1, 1, 0], "the static repeater gets it too")
        check(a.recv_all() == [], "the talker gets nothing back")

        a.send(voice(0, 1))
        a.send(ping("k0usy-a", "sunflower"))
        a.send(voice(1, 1))
        a.send(voice(2, 0))
        a.recv_all()
        got = keyups(b.recv_all())
        check(got == [1, 1, 0], "a PING from the talker is not an unkey (%s)" % got)

        x.send(voice(0, 1))
        check(keyups(b.recv_all()) == [], "audio from an unregistered address is ignored")

        static.sendto(voice(0, 1), refl)
        static.sendto(voice(1, 0), refl)
        got = kinds(a.recv_all())
        check(got == ["SRC asl1", 1, "SRC asl1", 0],
              "the static repeater's audio reaches a registered one, named by its line (%s)" % got)
        b.recv_all()
        c.recv_all()

        a.send(voice(0, 1))
        time.sleep(1.3)
        got = kinds(b.recv_all())
        check(got == ["SRC k0usy-a", 1, "SRC k0usy-a", 0],
              "a floor time-out names the talker before its unkey (%s)" % got)
        c.recv_all()
        static.settimeout(0.3)
        try:
            while True:
                static.recv(2048)
        except socket.timeout:
            pass

        print("\n[3] the NAT changes the address")
        a2 = Rpt(refl)
        check(a2.register("k0usy-a", "sunflower") == "REGISTERED", "the same name from a new address is REGISTERED")
        a.send(voice(0, 1))
        check(keyups(b.recv_all()) == [], "the old address is no longer that repeater")
        a2.send(voice(1, 1))
        a2.send(voice(2, 0))
        check(keyups(b.recv_all()) == [1, 0], "the new address is")

        print("\n[4] a repeater changes its name")
        check(b.register("k0usy-b2", "sunflower") == "REGISTERED", "a new name from the same address is REGISTERED")
        a2.send(voice(0, 1))
        a2.send(voice(1, 0))
        check(keyups(b.recv_all()) == [1, 0], "it gets one copy of the audio, not two")

        print("\n[5] codec conversion")
        o1, o2 = Rpt(refl), Rpt(refl)
        check(o1.register("op1", "lilac") == "REGISTERED" and o2.register("op2", "lilac") == "REGISTERED",
              "two repeaters in an opus group are REGISTERED")
        for r in (a, a2, b, c, o1, o2):
            r.recv_all(0.1)

        for k in range(7):
            a2.send(voice(k, 1, 1000 + k))
        a2.send(voice(7, 0))
        made = [p for p in o1.recv_all() if struct.unpack(">I", p[20:24])[0] == OPUS]
        got = [(t, s, k) for t, s, k, n in audio(made)]
        check(got == [(OPUS, 0, 1), (OPUS, 3, 1), (OPUS, 6, 1), (OPUS, 7, 0)],
              "PCM to an opus repeater: Opus, numbered by the first frame, the last padded (%s)" % got)
        check(audio(made)[-1][3] == 0, "... and the unkey is a bare Opus header")
        check(all(t == VOICE for t, *_ in audio(c.recv_all())), "a pcm repeater gets the PCM as it came")
        for r in (b, o2):
            r.recv_all(0.1)

        for k in (0, 1, 2, 4, 5):
            a2.send(voice(k, 1))
        a2.send(voice(6, 0))
        got = [(s, k) for t, s, k, n in audio(o1.recv_all())]
        check(got == [(0, 1), (3, 1), (6, 0)], "a lost PCM frame is filled with silence, and the timing holds (%s)" % got)
        for r in (b, c, o2):
            r.recv_all(0.1)

        for p in made:
            o2.send(p)
        got = [(t, s, k) for t, s, k, n in audio(c.recv_all())]
        check(got == [(VOICE, s, 1) for s in range(9)] + [(VOICE, 7, 0)],
              "Opus to a pcm repeater: three PCM frames a packet (%s)" % got)
        got = audio(b.recv_all())
        check([t for t, *_ in got] == [OPUS] * 4, "a multi repeater gets the Opus as it came")
        for r in (a2, o1):
            r.recv_all(0.1)

        for p in made[:1] + made[2:]:
            o2.send(p)
        got = [s for t, s, k, n in audio(c.recv_all()) if k]
        check(got == list(range(9)), "a lost Opus packet is covered by loss concealment (%s)" % got)
    finally:
        proc.terminate()
        proc.wait(timeout=5)
        os.unlink(conf.name)

    log.seek(0)
    text = log.read()
    print("\n[6] log")
    check("REGISTERED k0usy-a (k0usy)" in text, "REGISTERED is logged")
    check("REJECTED 'intruder'" in text and "unknown passphrase" in text, "REJECTED is logged, with why")
    check("MOVED k0usy-a (k0usy)" in text, "MOVED is logged")
    check("REPLACED k0usy-b (k0usy)" in text, "REPLACED is logged")
    check("KEY k0usy-a pcm" in text and "UNKEY k0usy-a" in text, "KEY and UNKEY are logged")
    if FAILS:
        print("\n---- reflector log ----\n" + text)
    print("\n==== %s ====" % ("all reflector checks passed" if not FAILS else "%d FAILED" % FAILS))
    return 1 if FAILS else 0


if __name__ == "__main__":
    sys.exit(main())
