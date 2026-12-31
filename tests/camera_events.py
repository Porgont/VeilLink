"""Observe only VeilLink DirectShow calls, for the duration of this console session."""
import argparse
import mmap
import struct
import time

EVENT = struct.Struct("<III20s6I")
N = 256


def watch(seconds):
    with mmap.mmap(-1, 8 + EVENT.size * N, tagname=r"Local\VeilLink.Camera.Diagnostics.v1") as mem:
        seq, magic = struct.unpack_from("<II", mem)
        if magic not in (0, 0x564c4301):
            raise RuntimeError("Unknown monitor version")
        struct.pack_into("<I", mem, 4, 0x564c4301)
        until = time.monotonic() + seconds
        print("VeilLink camera event monitor ready. No pixels or sound are collected.", flush=True)
        while time.monotonic() < until:
            head = struct.unpack_from("<I", mem)[0]
            if head > seq + N:
                seq = head - N
            while seq < head:
                pos = 8 + (seq % N) * EVENT.size
                done, tick, pid, raw, hr, sub, w, h, interval, detail = EVENT.unpack_from(mem, pos)
                if done != seq + 1:
                    break
                event = raw.partition(b"\0")[0].decode("ascii", "replace")
                name = sub.to_bytes(4, "little")
                fmt = name.decode("ascii") if all(32 <= c < 127 for c in name) else f"{sub:08x}"
                print(f"{tick} pid={pid} {event} hr={hr:08x} {fmt} {w}x{h} t={interval} extra={detail}", flush=True)
                seq += 1
            time.sleep(0.08)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--seconds", type=int, default=90)
    args = parser.parse_args()
    watch(args.seconds)
