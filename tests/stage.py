"""Stage mode: a pretend phone for screenshots and videos in the real game.

Everything on it is invented: the screen, the name of the phone, the messages and the
calls. No real phone and no adb take part. Run "build.cmd" first, then this, then the game.
It needs ffmpeg and Microsoft Edge. Another 512 x 1024 picture: python tests/stage.py PICTURE.png
"""
import atexit
import os
import shutil
import socket
import struct
import subprocess
import sys
import threading
import time
from pathlib import Path

from pretend_phone import packets, parse, serve

root = Path(__file__).resolve().parent.parent
here = root / "build" / "stage"
NAMES = {5: "answer", 6: "decline or hang up", 25: "silence the ring"}
NOTE = ("NotificationRecord(0x1: pkg={0} user=UserHandle{{0}} id=1 tag=null importance=4 key=0|{0}|1|null|1: "
        "Notification(channel=c flags=0x10 category={1} vis=PRIVATE))\nandroid.title=String ({2})\nmIntercept=false\nmInterruptionTimeMs={3}\n")


def show(call, note=""):
    (here / "new.txt").write_bytes(f"BEGIN\nmCallState={call}\n{note}END\n".encode())
    for _ in range(50):  # the pretend adb can have the file open
        try:
            return os.replace(here / "new.txt", here / "now.txt")
        except PermissionError:
            time.sleep(0.02)


def edge():
    for base in ("ProgramFiles(x86)", "ProgramFiles"):
        path = Path(os.environ.get(base, "")) / "Microsoft/Edge/Application/msedge.exe"
        if path.exists():
            return str(path)
    raise SystemExit("Microsoft Edge is missing. Give a 512 x 1024 picture instead.")


shutil.rmtree(here, ignore_errors=True)
here.mkdir(parents=True)
atexit.register(shutil.rmtree, here, ignore_errors=True)  # nobody must start these copies by accident
if len(sys.argv) > 1:
    picture = Path(sys.argv[1]).resolve()
else:
    picture = here / "screen.png"
    subprocess.run([edge(), "--headless=new", "--hide-scrollbars", "--window-size=512,1024", f"--user-data-dir={here / 'edge'}",
                    f"--screenshot={picture}", (root / "tools" / "stage-screen.html").as_uri()], check=True, capture_output=True)
    for _ in range(100):  # Edge can return before the picture is there
        if picture.exists() and picture.stat().st_size:
            break
        time.sleep(0.1)
    time.sleep(0.5)
subprocess.run(["ffmpeg", "-v", "error", "-y", "-loop", "1", "-framerate", "30", "-t", "1", "-i", str(picture), "-vf",
                "scale=512:1024:out_color_matrix=bt709:out_range=tv,format=yuv420p", "-c:v", "libx264", "-profile:v", "high",
                "-tune", "zerolatency", "-crf", "10", "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709",
                "-x264-params", "aud=1:keyint=30", "-f", "h264", str(here / "phone.h264")], check=True)

shutil.copy(root / "build" / "test" / "adb.exe", here)
shutil.copy(root / "build" / "vice-phone-link.exe", here / "stage-link.exe")
(here / "scrcpy-server-v5.1").write_bytes(b"")
(here / "paired").write_bytes(b"")
show(0)
listener = socket.create_server(("127.0.0.1", 0))
received = bytearray()
threading.Thread(target=serve, args=(listener, list(packets(here)), [], received), daemon=True).start()
link = subprocess.Popen([str(here / "stage-link.exe")], cwd=here,
                        env=dict(os.environ, FAKE_ADB_PORT=str(listener.getsockname()[1]), FAKE_ADB_NAME="Galaxy S23",
                                 FAKE_ADB_STAGE=str(here / "now.txt")))
atexit.register(lambda: (link.kill(), link.wait()))
print("STAGE MODE. This is a pretend phone with an invented person. Press Ctrl+C to stop.", flush=True)

seen = 0


def pressed(seconds, *codes):
    """Waits. Returns early if the game sends one of these Android keys."""
    global seen
    end = time.time() + seconds
    while time.time() < end:
        if link.poll() is not None:
            raise SystemExit("The link ended.")
        try:
            keys = [m[2] for m in parse(bytes(received)) if m[0] == "key" and m[1] == 0]
        except struct.error:  # one half of a message
            keys = []
        for key in keys[seen:]:
            seen += 1
            print("The phone got:", NAMES.get(key, key), flush=True)
            if key in codes:
                return key
        time.sleep(0.05)
    return None


number = 0
try:
    while True:
        pressed(12)
        number += 1
        message = NOTE.format("com.whatsapp", "msg", "Alex", number)
        print("A message from Alex", flush=True)
        show(0, message)
        pressed(14)
        print("Alex is calling", flush=True)
        call = NOTE.format("com.samsung.android.incallui", "call", "Alex", number)
        show(1, message + call)
        if pressed(25, 5, 6) == 5:
            show(2, message + call)
            pressed(15, 6)
        show(0, message)
except KeyboardInterrupt:
    pass
