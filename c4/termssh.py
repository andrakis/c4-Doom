#!/usr/bin/env python3
# termssh.py COLSxROWS SECONDS x|kitty -- SSH-ARGS... -- `doom -term` in C4IX over ssh
# (plan-termgame T2), OpenSSH's ssh -tt on a pty of this host's as a person's
# terminal would run it: the pty COLS x ROWS; Doom's questions answered (DA1,
# and the kitty protocol's with "kitty"); from the first frame, SECONDS of
# frames counted and their bytes; Up held with X's repeat (660 ms, then 40 ms)
# or kitty's press and release, in the middle; then Ctrl-C (byte 3, or CSI
# 99;5u under kitty). Prints the frames a second, the bytes a second and a
# frame's mean, and checks the HUD row came, the exit, and that every mode
# was turned off at the end. The ssh command is the args after "--".
import os, pty, sys, time, select, struct, fcntl, termios, signal

size, secs, mode = sys.argv[1], float(sys.argv[2]), sys.argv[3]
cols, rows = (int(v) for v in size.split('x'))
ssh = sys.argv[sys.argv.index('--') + 1:]
kitty = mode == 'kitty'
bad = []

pid, fd = pty.fork()
if pid == 0:
    fcntl.ioctl(0, termios.TIOCSWINSZ, struct.pack('HHHH', rows, cols, 0, 0))
    os.execvp(ssh[0], ssh)

out = bytearray()
answered = False
def pump(t):
    global answered
    end = time.time() + t
    while time.time() < end:
        r, _, _ = select.select([fd], [], [], 0.005)
        if r:
            try: out.extend(os.read(fd, 1 << 16))
            except OSError: return False
        if not answered and b'\x1b[c' in out:
            os.write(fd, (b'\x1b[?1u' if kitty else b'') + b'\x1b[?62;22c')
            answered = True
    return True

# up to 120 s for the login and Doom's start (its WAD, at 200 MHz), until its first frame
t_start = time.time()
while b'\x1b[?2026l' not in out and time.time() - t_start < 120:
    if not pump(0.2): break
start_s = time.time() - t_start
if b'\x1b[?2026l' not in out:
    bad.append('no frame in 120 s')
pump(3.0)                                   # past the first whole frames
n0, b0, t0 = out.count(b'\x1b[?2026l'), len(out), time.time()
half = secs / 2
pump(half - 1.0)
if kitty:
    os.write(fd, b'\x1b[1;1:1A'); pump(1.0); os.write(fd, b'\x1b[1;1:3A')
else:
    os.write(fd, b'\x1b[A'); pump(0.66)
    for i in range(10): os.write(fd, b'\x1b[A'); pump(0.04)
pump(max(0.0, t0 + secs - time.time()))
n1, b1, t1 = out.count(b'\x1b[?2026l'), len(out), time.time()
os.write(fd, b'\x1b[99;5u' if kitty else b'\x03')
t_c = time.time(); status = None
while time.time() - t_c < 15 and status is None:
    pump(0.05)
    w, st = os.waitpid(pid, os.WNOHANG)
    if w: status = st
if status is None:
    bad.append('still running 15 s after Ctrl-C'); os.kill(pid, signal.SIGKILL); os.waitpid(pid, 0)

frames, nbytes, dt = n1 - n0, b1 - b0, t1 - t0
fps = frames / dt if dt > 0 else 0
print(f"termssh: {size} {mode}: first frame {start_s:.1f} s after ssh started; {frames} frames in {dt:.1f} s = {fps:.1f} fps, "
      f"{nbytes / dt / 1024:.0f} KB/s, {nbytes / frames / 1024 if frames else 0:.1f} KB a frame; exit {status} "
      f"{time.time() - t_c:.1f} s after Ctrl-C")
tail = bytes(out[-300:])
if b' HEALTH ' not in out: bad.append('no HUD row')
if frames < 5: bad.append(f'only {frames} frames')
for m in [b'\x1b[?1049l', b'\x1b[?1003l', b'\x1b[<u', b'\x1b[?25h']:
    if m not in tail: bad.append(f'{m!r} not at the end')
for b in bad: print('termssh: FAIL:', b)
sys.exit(1 if bad else 0)
