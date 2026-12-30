# The display's end of tests/src/haptics.c: PORT leads to the session's socket. It starts the program as the app would, and
# prints each line about the motor, with the time until the next one, in half seconds.
import re, socket, sys, time

deadline = time.monotonic() + 40


def connect():
    while time.monotonic() < deadline:
        s = socket.create_connection(("127.0.0.1", int(sys.argv[1])))
        s.settimeout(1)
        try:  # adb takes the connection even if nobody is there yet
            s.sendall(b"z 1440 2560\n")
            if s.recv(65536):
                return s
        except OSError:
            pass
        s.close()
        time.sleep(0.1)
    sys.exit("no session")


def told(s):
    """The lines about the motor. In the end the program shuts Windows down."""
    rest = b""
    s.settimeout(15)
    while time.monotonic() < deadline:
        try:
            more = s.recv(65536)
        except OSError:
            return
        if not more:
            return
        *whole, rest = (rest + more).split(b"\n")
        for line in whole:
            if line.startswith(b"x "):
                return
            if re.match(rb"(s )?V ", line):
                yield time.monotonic(), line.decode()


s = connect()
s.sendall(b"r\tC:\\t\\haptics.exe\tshow\n")
all = list(told(s))
quick = [i for i, (_, line) in enumerate(all) if line == "V 90"]
for i, (at, line) in enumerate(all):
    # Of 10000 starts and stops at once it is chance how many the display hears of, but not how they end.
    if quick and quick[0] <= i <= quick[-1] + 1:
        if i > quick[-1]:
            print(f"V 90 and {line}, again and again" + (", ALL OF THEM" if len(quick) >= 10000 else ""))
    elif line.endswith(" 0") or i + 1 == len(all):
        print(line)
    else:
        print(f"{line} for {round((all[i + 1][0] - at) * 2) / 2} s")
