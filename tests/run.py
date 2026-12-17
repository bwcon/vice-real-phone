"""Runs the self-test in build/test. Needs ffmpeg.

Plays the part of the phone: a server on this PC that sends an H.264 video in the
format of the scrcpy server. The real phone link program and the real add-on do the rest.
"""
import atexit
import mmap
import os
import shutil
import socket
import subprocess
import threading
import time
from pathlib import Path

from pretend_phone import H, W, make_video, packets, parse, serve

here = Path(__file__).resolve().parent.parent / "build" / "test"


def game(program, expect, auto, long=False):
    env = dict(os.environ, FAKE_PHONE_EXPECT=expect)
    env.pop("VICE_REAL_PHONE_AUTO", None)
    if long:
        env["FAKE_PHONE_LONG"] = "1"
    if auto:
        env["VICE_REAL_PHONE_AUTO"] = "1"
    subprocess.run([str(here / program)], cwd=here, env=env, check=True)


subprocess.run([str(here / "unit.exe")], cwd=here, check=True)
(here / "vice-real-phone.ini").unlink(missing_ok=True)  # the add-on makes a new one
game("fake_phone.exe", "game", auto=False)
game("fake_phone.exe", "notice", auto=True)

make_video(here)
video = list(packets(here))
# The last turn finds its phone on "Wi-Fi": the link program asks for the code and pairs first.
for program, wifi in (("fake_phone.exe", False), ("fake_phone_runner.exe", False), ("fake_phone_runner.exe", True)):
    listener = socket.create_server(("127.0.0.1", 0))
    sent, received = [], bytearray()
    threading.Thread(target=serve, args=(listener, video, sent, received), daemon=True).start()
    port = str(listener.getsockname()[1])
    if wifi:
        for name in ("paired", "adb.log"):
            (here / name).unlink(missing_ok=True)
        (here / "scrcpy-server-v5.1").write_bytes(b"")
        # Another name, and gone after the test: it talks to the pretend adb, so nobody must start it.
        copy = here / "self-test-link.exe"
        atexit.register(copy.unlink, missing_ok=True)
        shutil.copy(here.parent / "vice-phone-link.exe", copy)
        link = subprocess.Popen([str(copy)], cwd=here, stdin=subprocess.PIPE,
                                env=dict(os.environ, FAKE_ADB_PORT=port))
        atexit.register(lambda: (link.kill(), link.wait()))  # before the copy goes away, also after a failure
        link.stdin.write(b"123456\n")
        link.stdin.close()
        time.sleep(2)
    else:
        link = subprocess.Popen([str(here.parent / "vice-phone-link.exe"), "--port", port])
    time.sleep(1)
    if wifi:
        with mmap.mmap(-1, 80, "Local\\ViceRealPhone.4") as memory:  # link.h
            for _ in range(100):
                if memory[16] or link.poll() is not None:
                    break
                time.sleep(0.1)
            assert memory[16:80].rstrip(b"\0") == b"Sam's Phone", memory[:80]
    game(program, "phone", auto=True, long=wifi)
    link.wait(timeout=10)  # it must stop by itself when the game closes
    assert link.returncode == 0 and len(sent) > 60, (link.returncode, len(sent))
    listener.close()
    messages = parse(received)
    # The call is answered at its own time, so it is not a part of the order.
    calls = [m for m in messages if m[0] == "key"]
    messages = [m for m in messages if m[0] != "key"]
    moves = [m for m in messages if m[0] == "touch" and m[1] == 2]
    expected = [
        ("back", 0), ("back", 1), ("scroll", messages[2][1], messages[2][2], W, H, 0, -4095, 0),
        ("touch", 0, -2, messages[3][3], messages[3][4], W, H, 0xFFFF, 0, 0),
        ("touch", 1, -2, *[m for m in messages if m[0] == "touch"][-1][3:5], W, H, 0, 0, 0)]
    assert [m for m in messages if m not in moves] == expected, messages
    # On "Wi-Fi" the pretend phone also rings: the self-test answers the call.
    assert calls == ([("key", 0, 5, 0, 0), ("key", 1, 5, 0, 0)] if wifi else []), calls
    if wifi:
        log = (here / "adb.log").read_text()
        assert log.count("\npair|") == 1 and "|forward|--remove|tcp:" + port in log and "123456" not in log, log
        addon = (here / "vice-real-phone.log").read_text().split("===")[-1]
        alerts = [line.split("alert: ")[1] for line in addon.splitlines() if "alert: " in line]
        assert alerts == ["message", "ringing", "in a call", "call ended"] and "SECRETNAME" not in addon, addon
        print("PASS: a message and a call reached the game, with no name in the log")
        print("PASS: paired on Wi-Fi with the code, and cleaned up")
    print("PASS: the phone got the mouse, and the game kept the keyboard")
assert b"Decline=PgDn" in (here / "vice-real-phone.ini").read_bytes()
print("PASS: everything")
