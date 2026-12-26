# termpty.py DOOM-HOST WAD [kitty] -- doom-host -term (dg-term.c) in a pty, as a
# 100x30 terminal plays it: the questions answered (DA1, and the kitty
# protocol's with "kitty"), Up held with X's repeat (660 ms, then 40 ms) or
# kitty's press and release, a click and a move of the mouse, a resize to
# 120x40, two seconds of not reading (the pty fills: frames must be dropped,
# not the game stopped), then Ctrl-C (CSI 99;5u under kitty). Checked: the alternate screen and the
# frames, Doom's key and mouse events (-termdebug), a whole redraw after the
# resize, frames again after the stall, a clean exit, everything turned off
# and the terminal cooked again. Run from a scratch directory.
import os, pty, sys, time, select, struct, fcntl, termios, signal

doom, wad = sys.argv[1], sys.argv[2]
kitty = len(sys.argv) > 3 and sys.argv[3] == 'kitty'
UP = 0xad                                   # doomkeys.h KEY_UPARROW
bad = []

pid, fd = pty.fork()
if pid == 0:
    fcntl.ioctl(0, termios.TIOCSWINSZ, struct.pack('HHHH', 30, 100, 0, 0))
    os.execv(doom, [doom, '-iwad', wad, '-term', '-termdebug', 'dbg.txt'])

out = bytearray()
answered = False
def pump(t, read=True):
    global answered
    end = time.time() + t
    while time.time() < end:
        if not read: time.sleep(0.01); continue
        r, _, _ = select.select([fd], [], [], 0.01)
        if r:
            try: out.extend(os.read(fd, 65536))
            except OSError: return
        if not answered and b'\x1b[c' in out:
            os.write(fd, (b'\x1b[?1u' if kitty else b'') + b'\x1b[?62;22c')
            answered = True
def send(b): os.write(fd, b)

pump(2.5)                                    # the probe, then the title screen's frames
t_up = time.time()
if kitty:
    send(b'\x1b[1;1:1A'); pump(1.0); send(b'\x1b[1;1:3A')
else:
    send(b'\x1b[A'); t_first = time.time(); pump(0.66)
    for i in range(20): send(b'\x1b[A'); t_last = time.time(); pump(0.04)
pump(0.5)
send(b'\x1b[<0;10;5M'); pump(0.05); send(b'\x1b[<0;10;5m'); pump(0.05)
send(b'\x1b[<35;10;5M'); pump(0.02); send(b'\x1b[<35;12;5M'); pump(0.3)
n_clear = out.count(b'\x1b[2J')
fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack('HHHH', 40, 120, 0, 0))
os.kill(pid, signal.SIGWINCH)
pump(1.0)
n_clear2 = out.count(b'\x1b[2J')
frames_before = out.count(b'\x1b[?2026l')
pump(2.0, read=False)                        # not reading: the pty fills
pump(1.5)
frames_after = out.count(b'\x1b[?2026l')
send(b'\x1b[99;5u' if kitty else b'\x03')        # Ctrl-C, as each kind of terminal sends it
t_c = time.time(); status = None
while time.time() - t_c < 8 and status is None:
    pump(0.05)
    wpid, st = os.waitpid(pid, os.WNOHANG)
    if wpid: status = st
quit_s = time.time() - t_c
if status is None:
    bad.append('still running 8 s after Ctrl-C'); os.kill(pid, signal.SIGKILL); os.waitpid(pid, 0); status = -1
elif quit_s > 1.0:
    bad.append(f'ended {quit_s:.2f} s after Ctrl-C')
attrs = termios.tcgetattr(fd)
lflag = attrs[3]

def check(ok, what):
    if not ok: bad.append(what)
check(b'\x1b[?1049h' in out, 'no alternate screen')
check(frames_before > 20, f'only {frames_before} frames in the first seconds')
check(n_clear2 > n_clear, 'no whole redraw after the resize')
check(frames_after > frames_before + 10, f'no frames after the stall ({frames_before} -> {frames_after})')
check(status == 0, f'exit status {status}')
tail = bytes(out[-200:])
for m in [b'\x1b[?1049l', b'\x1b[?1003l', b'\x1b[?1006l', b'\x1b[<u', b'\x1b[?25h']:
    check(m in tail, f'{m!r} not sent at the end')
check(lflag & termios.ICANON and lflag & termios.ECHO, 'the terminal was not cooked again')
check(b'\x1b[?1003h' in out and b'\x1b[?1006h' in out, 'the mouse was not asked for')
check(b' HEALTH ' in out and b' fps' in out, 'no HUD row')
if kitty: check(b'\x1b[>11u' in out, 'kitty flags not pushed after its answer')
dbg = open('dbg.txt').read().split('\n')
ups = [l for l in dbg if l.endswith(f'key {UP} down') or l.endswith(f'key {UP} up')]
if kitty:
    check([l.split()[-1] for l in ups] == ['down', 'up'], f'kitty Up: {ups}')
    check(any(l.endswith('kitty') for l in dbg), 'no kitty line in the log')
    if len(ups) == 2:
        held = int(ups[1].split()[0]) - int(ups[0].split()[0])
        check(900 <= held <= 1200, f'kitty Up held {held} ms')
else:
    # a tap (down, up), then down again at the first repeat, up after the last
    check([l.split()[-1] for l in ups] == ['down', 'up', 'down', 'up'], f'X Up: {ups}')
    if len(ups) == 4:
        t = [int(l.split()[0]) for l in ups]
        check(40 <= t[1] - t[0] <= 120, f'tap {t[1] - t[0]} ms')
        check(550 <= t[2] - t[0] <= 800, f'first repeat at {t[2] - t[0]} ms')
        # let go 2.5 repeat intervals or so after the last repeat was sent (the
        # two clocks differ: compare spans), Doom's tics (28 ms) on top
        lag = (t[3] - t[0]) - int((t_last - t_first) * 1000)
        check(60 <= lag <= 250, f'released {lag} ms after the last repeat')
mice = [l for l in dbg if ' mouse ' in l]
check(any(l.endswith('mouse 1 0') for l in mice), f'no left click: {mice}')
check(any(l.endswith('mouse 0 128') for l in mice), f'no turn of 2 cells (128): {mice}')
print(f"termpty: {'kitty' if kitty else 'X repeat'}: {len(out)} bytes, {frames_after} frames, resize redraw {n_clear}->{n_clear2}, exit {status} {quit_s:.2f} s after Ctrl-C")
if bad:
    for b in bad: print('termpty: FAIL:', b)
    sys.exit(1)
print('termpty: ok')
