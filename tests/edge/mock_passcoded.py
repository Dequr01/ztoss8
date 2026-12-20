#!/usr/bin/env python3
"""Isolated SOCK_SEQPACKET mock of zrn-passcoded for headless edge tests.

Uses a test-only dummy PIN passed via argv/env (never touches system PIN or /etc).
"""
import os
import signal
import socket
import sys
import time

sock_path = sys.argv[1]
test_pin = os.environ.get("MOCK_TEST_PIN", "1234")
enabled = os.environ.get("MOCK_ENABLED", "1")
length = len(test_pin)

if os.path.exists(sock_path):
    os.unlink(sock_path)

srv = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
srv.bind(sock_path)
os.chmod(sock_path, 0o600)
srv.listen(8)

failures = 0
locked_until = 0
running = True

def stop(_sig, _frm):
    global running
    running = False

signal.signal(signal.SIGTERM, stop)
signal.signal(signal.SIGINT, stop)
srv.settimeout(0.2)

while running:
    try:
        conn, _ = srv.accept()
    except socket.timeout:
        continue
    except OSError:
        break
    try:
        data = conn.recv(4096).decode("utf-8", errors="replace")
        now = int(time.time())
        lines = [l.strip() for l in data.splitlines() if l.strip()]
        cmd = lines[0] if lines else ""
        if cmd == "status":
            reply = (
                f"ok\nenabled={enabled}\nkind=pin\nlength={length}\n"
                f"failures={failures}\nlocked_until={locked_until}\nnow={now}\n"
            )
        elif cmd == "verify":
            kv = dict(l.split("=", 1) for l in lines[1:] if "=" in l)
            if locked_until > now:
                reply = f"error\ncode=locked\nfailures={failures}\nlocked_until={locked_until}\nnow={now}\n"
            elif kv.get("pass", "") == test_pin:
                failures = 0
                locked_until = 0
                reply = f"ok\nfailures=0\nlocked_until=0\nnow={now}\n"
            else:
                failures += 1
                if failures >= 5:
                    locked_until = now + 30
                    reply = f"error\ncode=locked\nfailures={failures}\nlocked_until={locked_until}\nnow={now}\n"
                else:
                    reply = f"error\ncode=wrong\nfailures={failures}\nlocked_until=0\nnow={now}\n"
        else:
            reply = "error\ncode=unknown\n"
        conn.send(reply.encode("utf-8"))
    except OSError:
        pass
    finally:
        conn.close()

srv.close()
if os.path.exists(sock_path):
    os.unlink(sock_path)
