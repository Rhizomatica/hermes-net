"""Loopback VARA handoff test. Run with make check-session on Linux."""
import os
import select
import signal
import socket
import subprocess
import sys
import time

# Never use a station's IPC keys or expose its processes to a test daemon.
if not __debug__:
    sys.exit("Run the tests without Python optimization")
ipc = os.readlink("/proc/self/ns/ipc")
if "--isolated" not in sys.argv:
    os.execvp("unshare", ["unshare", "-Uripf", "--mount-proc", "--kill-child", sys.executable,
                          *sys.argv, "--isolated", ipc])
if os.getpid() != 1 or ipc == sys.argv[-1]:
    sys.exit("The test requires private IPC and PID namespaces")


def listeners():
    for _ in range(50):
        ctl, data = socket.socket(), socket.socket()
        ctl.bind(("127.0.0.1", 0))
        port = ctl.getsockname()[1]
        try:
            data.bind(("127.0.0.1", port + 1))
        except OSError:
            ctl.close()
            data.close()
            continue
        for sock in ctl, data:
            sock.listen()
            sock.settimeout(8)
        return ctl, data, port
    raise RuntimeError("no adjacent ports available")


def command(expected):
    line = bytearray()
    while not line.endswith(b"\r"):
        byte = ctl.recv(1)
        assert byte, "control socket closed"
        line.extend(byte)
    assert line == expected + b"\r", line


def caller(name):
    p = subprocess.Popen(["./uuport", "-c", name], stdin=subprocess.PIPE,
                         stdout=subprocess.PIPE)
    p.stdin.write(name.encode())
    p.stdin.flush()
    return p


def check_call(p, name):
    command(b"CONNECT TEST " + name)
    ctl.sendall(b"CONNECTED TEST " + name + b" 2300\r")
    assert data.recv(len(name), socket.MSG_WAITALL) == name
    data.sendall(b"Shere")
    greeting = bytearray()
    while len(greeting) < 5:
        assert select.select([p.stdout], [], [], 6)[0], "no greeting"
        chunk = os.read(p.stdout.fileno(), 5 - len(greeting))
        assert chunk, "bridge closed before greeting"
        greeting.extend(chunk)
    assert greeting == b"Shere", greeting


control_listener, data_listener, base = listeners()
args = ["./uucpd-session-test", "-r", "vara", "-o", "none", "-a", "127.0.0.1",
        "-p", str(base), "-c", "TEST"]
assert subprocess.run(["./uuport"], timeout=3).returncode != 0
daemon = subprocess.Popen(args)
ctl = control_listener.accept()[0]
data = data_listener.accept()[0]
ctl.settimeout(10)
data.settimeout(6)
for line in [b"MYCALL TEST", b"LISTEN ON", b"PUBLIC OFF", b"COMPRESSION OFF", b"BW2300"]:
    command(line)
assert subprocess.run(args, timeout=3).returncode != 0, "second daemon admitted"

# A local EOF must deliver the UUCP shutdown sequence before hanging up.
# Cover the called child exiting and an outgoing caller closing its pipe.
ctl.sendall(b"CONNECTED REMOTE TEST 2300\r")
assert data.recv(5, socket.MSG_WAITALL) == b"Shere"
ctl.sendall(b"CONNECTED REMOTE TEST 2300\r")  # repeated notification
data.sendall(b"finish\n")
assert data.recv(6, socket.MSG_WAITALL) == b"OOOOOO", "called child's final bytes lost"
command(b"DISCONNECT")
ctl.sendall(b"DISCONNECTED\r")

outgoing = caller("LOCAL")
check_call(outgoing, b"LOCAL")
outgoing.stdin.write(b"OOOOOO")
outgoing.stdin.close()
assert outgoing.wait(timeout=4) == 0
assert data.recv(6, socket.MSG_WAITALL) == b"OOOOOO", "outgoing final bytes lost"
command(b"DISCONNECT")
ctl.sendall(b"DISCONNECTED\r")

# Keep the last chunk under backpressure past local EOF. It must still be
# delivered if BUFFER clears, but discarded on a peer disconnect or a
# rejected call. A leaked tail would precede the next call's first payload.
for event in ("resume", "peer_close", "new_call"):
    held = caller("HELD")
    check_call(held, b"HELD")
    ctl.sendall(b"BUFFER 8192\r")
    time.sleep(0.2)
    held.stdin.write(b"tail")
    held.stdin.close()
    assert held.wait(timeout=4) == 0
    assert not select.select([ctl, data], [], [], 1.1)[0], "premature send or disconnect"
    if event == "peer_close":
        ctl.sendall(b"DISCONNECTED\rBUFFER 0\r")
    elif event == "new_call":
        ctl.sendall(b"CONNECTED OTHER TEST 2300\rBUFFER 0\r")
        command(b"DISCONNECT")
        assert not select.select([data], [], [], 1.2)[0], "sent old tail to rejected caller"
        ctl.sendall(b"DISCONNECTED\r")
    else:
        ctl.sendall(b"BUFFER 0\r")
        assert data.recv(4, socket.MSG_WAITALL) == b"tail"
        command(b"DISCONNECT")
        ctl.sendall(b"DISCONNECTED\r")

first = caller("FIRST")
check_call(first, b"FIRST")
# Leave old TX pending behind modem backpressure. SECOND must be the
# first data the modem receives after reconnecting.
ctl.sendall(b"BUFFER 8192\r")
time.sleep(0.2)
first.stdin.write(b"stale TX")
first.stdin.flush()
assert not select.select([data], [], [], 1.5)[0], "backpressure ignored"
started = time.monotonic()
second = caller("SECOND")
time.sleep(0.4)
assert second.poll() is None, "uuport refused the waiting caller"
first.stdin.close()
assert first.wait(timeout=4) == 0
command(b"DISCONNECT")
# A fresh CONNECTED cannot cancel the watchdog while cleanup is pending.
ctl.sendall(b"CONNECTED TEST OTHER 2300\r")
command(b"DISCONNECT")
data.sendall(b"stale")
if "--watchdog" in sys.argv:
    assert second.wait(timeout=65) != 0, "waiter failed to time out"
    assert time.monotonic() - started >= 60, "waiter exited early"
    second = caller("SECOND")
    ctl.settimeout(45)
else:
    ctl.sendall(b"DISCONNECTED\r")
check_call(second, b"SECOND")
ctl.sendall(b"DISCONNECTED\r")
assert second.wait(timeout=4) == 0
third = caller("THIRD")
check_call(third, b"THIRD")
# Hold the bridge alive across a daemon crash. Restart must fail until both
# owners have gone. Then SEM_UNDO must allow startup with the same keys.
third.send_signal(signal.SIGSTOP)
os.waitpid(third.pid, os.WUNTRACED)
daemon.kill()
daemon.wait(timeout=5)
assert subprocess.run(args, timeout=3).returncode != 0, "live bridge displaced"
third.kill()
third.wait(timeout=5)
assert subprocess.run(["./uuport"], timeout=3).returncode != 0, "stale daemon accepted"
daemon = subprocess.Popen(args)
ctl = control_listener.accept()[0]
data = data_listener.accept()[0]
ctl.settimeout(5)
command(b"MYCALL TEST")
daemon.terminate()
daemon.wait(timeout=5)
print("PASS: exclusive ownership, back-to-back calls, stale data drain and restart")
