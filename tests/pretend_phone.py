"""The pretend phone of run.py and stage.py: the video and control protocol of the scrcpy server 5.1."""
import socket
import struct
import subprocess
import threading
import time

W, H = 512, 1024
BOX = "drawbox=x={}:y={}:w=48:h=48:color={}:t=fill"


def make_video(here):
    corners = [(0, 0, "0xff0000"), (W - 48, 0, "0x00ff00"), (0, H - 48, "0x0000ff"), (W - 48, H - 48, "0xffff00")]
    filters = ["format=gbrp"] + [BOX.format(*c) for c in corners] + ["scale=out_color_matrix=bt709:out_range=tv", "format=yuv420p"]
    subprocess.run(
        ["ffmpeg", "-v", "error", "-y", "-f", "lavfi", "-i", f"testsrc2=size={W}x{H}:rate=60:duration=4", "-vf", ",".join(filters),
         "-c:v", "libx264", "-profile:v", "high", "-tune", "zerolatency", "-crf", "12", "-colorspace", "bt709", "-color_primaries", "bt709",
         "-color_trc", "bt709", "-x264-params", "aud=1:keyint=60", "-f", "h264", str(here / "phone.h264")], check=True)


def packets(here):
    """The same split as Android's encoder: one packet with SPS and PPS, then one for each picture."""
    data = (here / "phone.h264").read_bytes()
    first = True
    for picture in data.split(b"\0\0\0\1\x09")[1:]:
        nals = [n for n in picture[1:].replace(b"\0\0\0\1", b"\0\0\1").split(b"\0\0\1") if n]
        kinds = [n[0] & 31 for n in nals]
        setup = b"".join(b"\0\0\0\1" + n for n, k in zip(nals, kinds) if k in (7, 8))
        if first:
            yield 1 << 62, setup
        first = False
        yield (1 << 61 if 5 in kinds else 0), b"".join(b"\0\0\0\1" + n for n, k in zip(nals, kinds) if k in (1, 5))


def serve(listener, video, sent, received):
    connection, _ = listener.accept()
    connection.sendall(b"\0")  # the server's first byte, on the first connection only
    control, _ = listener.accept()

    def read():
        while data := control.recv(4096):
            received.extend(data)

    threading.Thread(target=read, daemon=True).start()
    connection.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    try:
        connection.sendall(b"h264" + struct.pack(">III", 1 << 31, W, H))
        while True:
            for flags, packet in video:
                connection.sendall(struct.pack(">QI", flags, len(packet)) + packet)
                sent.append(1)
                time.sleep(1 / 70)
    except OSError:
        pass


def parse(data):
    """Reads control messages as scrcpy's ControlMessageReader.java does."""
    at = 0

    def take(form):
        nonlocal at
        values = struct.unpack_from(">" + form, data, at)
        at += struct.calcsize(">" + form)
        return values

    out = []
    while at < len(data):
        kind, = take("B")
        if kind == 0:
            out.append(("key", *take("Biii")))
        elif kind == 1:
            size, = take("i")
            out.append(("text", bytes(data[at:at + size]).decode()))
            at += size
        elif kind == 2:
            out.append(("touch", *take("BqiiHHHii")))
        elif kind == 3:
            out.append(("scroll", *take("iiHHhhi")))
        elif kind == 4:
            out.append(("back", *take("B")))
        else:
            raise AssertionError(f"unknown message {kind}")
    return out
