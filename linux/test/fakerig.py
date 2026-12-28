# A pretend Icom IC-7300MKII (CI-V address B6) on a pseudo terminal: 14.074 MHz USB-D, S meter moving.
import os, pty, sys, tty, time
m, s = pty.openpty(); tty.setraw(m); tty.setraw(s)
os.system(f"sudo ln -sf {os.ttyname(s)} {sys.argv[1]}; sudo chmod 666 {os.ttyname(s)}")
bcd = lambda v, n: bytes.fromhex(str(v).zfill(n * 2))
freq, mode, buf, n = 14074000, 1, b"", 0
log = open("out/rig.log", "w", buffering=1)
while True:
    try: buf += os.read(m, 256)
    except OSError: time.sleep(.2); continue
    while b"\xfd" in buf:
        f, buf = buf.split(b"\xfd", 1); i = f.rfind(b"\xfe\xfe")
        if i < 0 or len(f) < i + 5: continue
        to, frm, p = f[i+2], f[i+3], f[i+4:]
        n += 1
        if n < 40 or p[0] in (5, 6): log.write(f"{to:02x} {p.hex()}\n")
        if to != 0xB6: continue
        c = p[0]; r = b"\xfa"
        if c == 3: r = b"\x03" + bcd(freq, 5)[::-1]
        elif c == 4: r = bytes([4, mode]) + (b"" if os.path.exists("/tmp/nofilter") else b"\x01")
        elif p in (b"\x16\x02", b"\x11"): r = p + (b"\x01" if c == 0x16 else b"\x20")   # preamp 1, attenuator 20 dB
        elif c == 5: freq = int(p[1:6][::-1].hex()); r = b"\xfb"
        elif c == 6: mode = p[1]; r = b"\xfb"
        elif p[:2] == b"\x1a\x06": r = (b"\x1a\x06\x01\x01" if len(p) == 2 else b"\xfb")
        elif p[:2] == b"\x14\x0a": r = b"\x14\x0a" + bcd(128, 2)
        elif p[:2] == b"\x15\x02": r = b"\x15\x02" + bcd(60 + n % 80, 2)
        elif p[:2] == b"\x15\x11": r = b"\x15\x11" + bcd(143, 2)
        elif p[:2] == b"\x15\x12": r = b"\x15\x12" + bcd(48, 2)
        elif p[:2] == b"\x1c\x00": r = b"\x1c\x00" + (b"\x01" if os.path.exists("/tmp/tx") else b"\x00")   # /tmp/tx: transmitting
        os.write(m, b"\xfe\xfe" + bytes([frm, 0xB6]) + r + b"\xfd")
