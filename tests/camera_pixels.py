"""Check synthetic camera packets with a separate parser and FFmpeg. No webcam access."""
from io import BytesIO
from pathlib import Path
import struct
import subprocess
import sys

COLORS = [(81, 90, 240), (145, 54, 34), (41, 240, 110), (235, 128, 128), (16, 128, 128)]
RGB = [(255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 255), (0, 0, 0)]
DIB = {"RGB24": 24, "ARGB32": 32, "RGB32": 32, "RGB555": 16, "RGB565": 16,
       "ARGB4444": 16, "ARGB1555": 16, "A2R10G10B10": 32, "A2B10G10R10": 32,
       "RGB8": 8, "RGB4": 4, "RGB1": 1}
NV = {"NV12": (2, 2), "NV21": (2, 2), "NV16": (2, 1), "NV61": (2, 1),
      "NV24": (1, 1), "NV42": (1, 1), "NV11": (4, 1)}
PLANAR = {"I420": (2, 2), "IYUV": (2, 2), "YU12": (2, 2), "YV12": (2, 2),
          "I422": (2, 1), "Y42B": (2, 1), "YV16": (2, 1), "I444": (1, 1),
          "Y444": (1, 1), "YV24": (1, 1), "YVU9": (4, 4)}
ALIASES = {"YUYV": "YUY2", "YUNV": "YUY2", "UYNV": "UYVY", "Y422": "UYVY", "2vuy": "UYVY"}


def similar(actual, expected, delta=4):
    assert len(actual) == len(expected)
    assert max(abs(a-b) for a, b in zip(actual, expected)) <= delta, (actual, expected)


def dib(name, frame, w, h, x, y, top_down, color):
    bits = DIB[name]
    pitch = ((w * bits + 31) // 32) * 4
    assert len(frame) == pitch * h
    row = y if top_down else h - 1 - y
    offset = row * pitch + x * bits // 8
    length = (bits + 7) // 8
    value = int.from_bytes(frame[offset:offset+length], "little")
    assert not any(frame[row * pitch + (w * bits+7)//8:(row+1)*pitch])
    if bits == 1:
        assert ((value >> (7-x%8)) & 1) == int(color in (1, 3))
        return
    if bits == 4:
        value = (value >> (4 if x % 2 == 0 else 0)) & 15
    if name in ("ARGB32", "RGB32"):
        assert value >> 24 == 255
    if name == "ARGB1555":
        assert value >> 15 == 1
    if name == "ARGB4444":
        assert value >> 12 == 15
    if name.startswith("A2"):
        assert value >> 30 == 3
    widths = {"RGB565": (5, 6, 5), "RGB555": (5, 5, 5), "ARGB1555": (5, 5, 5),
              "ARGB4444": (4, 4, 4), "A2R10G10B10": (10, 10, 10), "A2B10G10R10": (10, 10, 10),
              "RGB4": (1, 2, 1), "RGB8": (2, 3, 3)}.get(name, (8, 8, 8))
    channels = []
    for width in widths:
        mask = (1 << width) - 1
        channels.append((value & mask) * 255 // mask)
        value >>= width
    if name != "A2B10G10R10":
        channels.reverse()
    similar(channels, RGB[color])


def check_pixel(name, frame, w, h, x, y, color, top_down):
    name = ALIASES.get(name, name)
    if name in DIB:
        return dib(name, frame, w, h, x, y, top_down, color)
    luma, u, v = COLORS[color]
    pos, area = y * w + x, w * h
    if name in NV or name in PLANAR:
        dx, dy = (NV if name in NV else PLANAR)[name]
        c = (y // dy) * (w // dx) + x // dx
        plane = area // (dx * dy)
        assert len(frame) == area + 2 * plane and frame[pos] == luma
        if name in NV:
            a, b = frame[area+2*c:area+2*c+2]
        else:
            a, b = frame[area+c], frame[area+plane+c]
        swap = name in {"NV21", "NV61", "NV42", "YV12", "YV16", "YV24", "YVU9"}
        assert (a, b) == ((v, u) if swap else (u, v)), (a, b, u, v)
        return
    if name in {"Y800", "GREY", "Y8", "I400", "Y16"}:
        size = 2 if name == "Y16" else 1
        gray = round((luma-16)*255/219)
        assert len(frame) == area * size
        assert frame[pos*size:(pos+1)*size] == bytes([gray]) * size
        return
    if name == "HDYC":
        yy, cb, cr = [(63, 102, 240), (173, 42, 26), (32, 240, 118),
                      (235, 128, 128), (16, 128, 128)][color]
        offset = (pos // 2) * 4
        similar(frame[offset:offset+4], [cb, yy, cr, yy], 3)
        return
    if name == "v210":
        pitch = ((w+47)//48)*128
        assert len(frame) == pitch*h
        row = frame[y*pitch:(y+1)*pitch]
        words = struct.unpack(f"<{pitch//4}I", row)
        assert all(word < (1 << 30) for word in words)
        samples = [(word >> shift) & 1023 for word in words for shift in (0, 10, 20)]
        assert not any(samples[w*2:])
        base = (x//2)*4
        assert samples[base:base+4] == [u*4, luma*4, v*4, luma*4]
        return
    if name in {"P010", "P016", "P210", "P216", "P410", "P416"}:
        dy = 2 if name in {"P010", "P016"} else 1
        dx = 1 if name in {"P410", "P416"} else 2
        assert len(frame) == 2*area + 4*area//(dx*dy)
        assert struct.unpack_from("<H", frame, pos * 2)[0] == luma * 256
        c = (y // dy) * (w // dx) + x // dx
        assert struct.unpack_from("<HH", frame, area * 2 + c * 4) == (u * 256, v * 256)
        return
    packed = {
        "YUY2": (2, bytes([luma, u, luma, v])), "YVYU": (2, bytes([luma, v, luma, u])),
        "UYVY": (2, bytes([u, luma, v, luma])), "VYUY": (2, bytes([v, luma, u, luma])),
        "AYUV": (1, bytes([v, u, luma, 255])), "Y211": (4, bytes([luma, u, luma, v])),
        "Y411": (4, bytes([u, luma, luma, v, luma, luma])),
        "Y41P": (8, bytes([u, luma, v, luma] * 2 + [luma] * 4)),
        "Y41T": (8, bytes([u, luma | 1, v, luma | 1] * 2 + [luma | 1] * 4)),
        "Y42T": (2, bytes([u, luma | 1, v, luma | 1])),
        "v216": (2, struct.pack("<4H", u*256, luma*256, v*256, luma*256)),
        "v308": (1, bytes([v, luma, u])), "v408": (1, bytes([u, luma, v, 235])),
        "v410": (1, struct.pack("<I", ((v*4 << 20) + (luma*4 << 10) + u*4) << 2)),
        "Y210": (2, struct.pack("<4H", luma*256, u*256, luma*256, v*256)),
        "Y410": (1, struct.pack("<I", (3 << 30) + (v*4 << 20) + (luma*4 << 10) + u*4)),
        "Y416": (1, struct.pack("<4H", u*256, luma*256, v*256, 65535)),
    }
    block, expected = packed["Y210" if name == "Y216" else name]
    offset = (pos // block) * len(expected)
    assert len(frame) == area * len(expected) // block
    assert frame[offset:offset+len(expected)] == expected


def decode(codec, packets, w, h):
    if codec in {"VP80", "VP90"}:
        # IVF is only a demuxing envelope for the reference decoder.
        header = struct.pack("<4sHH4sHHIIII", b"DKIF", 0, 32, codec.encode("ascii"),
                             w, h, 60, 1, len(packets), 0)
        stream = header + b"".join(struct.pack("<IQ", len(p), i) + p for i, p in enumerate(packets))
        codec = "ivf"
    else:
        stream = b"".join(packets)
    command = ["ffmpeg", "-nostdin", "-v", "error", "-xerror", "-f", codec, "-i", "pipe:0",
               "-fps_mode", "passthrough", "-f", "rawvideo", "-pix_fmt", "rgb24", "pipe:1"]
    raw = subprocess.check_output(command, input=stream, timeout=20)
    size = w*h*3
    assert len(raw) == size * len(packets)
    return [raw[i:i+size] for i in range(0, len(raw), size)]


def verify(path):
    stream = BytesIO(subprocess.check_output([str(path), "--packets"], timeout=120))
    names = set()
    while header := stream.readline():
        name, *fields = header.decode("ascii").split()
        w, h, flip, count, *sizes = map(int, fields)
        assert count == len(sizes) == 8
        packets = [stream.read(length) for length in sizes]
        codec = {"VP80": "VP80", "VP90": "VP90", "MJPG": "mjpeg",
                 "H264": "h264", "X264": "h264", "H265": "hevc", "HEVC": "hevc"}.get(name.upper())
        compressed = codec is not None
        frames = decode(codec, packets, w, h) if compressed else packets
        if compressed:
            # Both a privacy packet and a mid-stream image must decode in isolation.
            for index in (2, 3):
                assert decode(codec, [packets[index]], w, h)[0] == frames[index]
        for i, frame in enumerate(frames):
            for q in range(4):
                x = (1 + 2 * (q % 2)) * w // 4
                y = (1 + 2 * (q // 2)) * h // 4
                expected = (q ^ 3 if i == 2 else q) if i in {1, 2, 5} else 4
                try:
                    if compressed:
                        pos = (y*w+x)*3
                        similar(frame[pos:pos+3], RGB[expected], delta=12)
                        if expected == 4:
                            assert max(frame) <= 4
                    else:
                        check_pixel(name, frame, w, h, x, y, expected, flip)
                        check_pixel(name, frame, w, h, x+1, y+1, expected, flip)
                except AssertionError as error:
                    raise AssertionError((name, w, h, i, x, y, expected, str(error))) from error
        names.add(name)
    assert NV.keys() <= names and DIB.keys() <= names and PLANAR.keys() <= names
    for group in ({"H264", "h264", "x264", "X264"}, {"H265", "h265", "HEVC", "hevc"}):
        assert not names & group or group <= names
    optional = {"H264", "h264", "x264", "X264", "H265", "h265", "HEVC", "hevc", "VP80", "VP90"}
    assert len(names - optional) == 67
    print(f"{path.name} passed {len(names)} subtype checks, including {', '.join(NV)}", flush=True)


if __name__ == "__main__":
    if not __debug__ or len(sys.argv) < 2:
        raise SystemExit("Use python tests/camera_pixels.py PATH_TO_CameraPixels.exe")
    for filename in sys.argv[1:]:
        verify(Path(filename).resolve())
