#!/usr/bin/env python3
"""Build the built-in demo from the CELESTA track of the supplied MIDI.

The Dance of the Sugar Plum Fairy is public domain (Tchaikovsky, 1892).  This
script reads the MIDI arrangement in the app root, keeps the CELESTA part, cuts
the first complete statement of the theme (the A-B-A phrase) and writes the note
table the firmware plays.  Only note data is generated; no audio is shipped.

Run from the app root:  python tools/make_demo.py
Writes firmware/physical-drummer/demo_data.h
"""

import glob
import struct
import sys
from pathlib import Path

# The first celesta entrance starts around here; a little before the first note
# is harmless because the script anchors on the first celesta onset anyway.
WINDOW_END_S = 35.0   # end of the repeated theme statement (A-B-A)
TAIL_S = 1.0          # let the last chord ring before the loop restarts
MIN_LEN_MS = 50


def read_var(buf, i):
    v = 0
    while True:
        c = buf[i]
        i += 1
        v = (v << 7) | (c & 0x7F)
        if not (c & 0x80):
            return v, i


def parse(path):
    data = path.read_bytes()
    if data[:4] != b"MThd":
        sys.exit(f"{path} is not a Standard MIDI File")
    hlen = struct.unpack(">I", data[4:8])[0]
    _fmt, ntr, division = struct.unpack(">HHH", data[8:14])
    off = 8 + hlen
    tracks = []
    for _ in range(ntr):
        if data[off:off + 4] != b"MTrk":
            sys.exit("corrupt MIDI: missing MTrk")
        ln = struct.unpack(">I", data[off + 4:off + 8])[0]
        tracks.append(data[off + 8:off + 8 + ln])
        off += 8 + ln
    return tracks, division


def scan(track):
    """Yield (tick, status, data) for every channel/meta/sysex message."""
    i = 0
    tick = 0
    status = 0
    while i < len(track):
        dt, i = read_var(track, i)
        tick += dt
        if i >= len(track):
            return
        c = track[i]
        if c & 0x80:
            status = c
            i += 1
        if status == 0xFF:
            mtype = track[i]
            i += 1
            ln, i = read_var(track, i)
            yield tick, 0xFF, (mtype, track[i:i + ln])
            i += ln
            continue
        if status in (0xF0, 0xF7):
            ln, i = read_var(track, i)
            i += ln
            continue
        typ = status & 0xF0
        if typ in (0x80, 0x90, 0xA0, 0xB0, 0xE0):
            yield tick, typ, (track[i], track[i + 1])
            i += 2
        elif typ in (0xC0, 0xD0):
            yield tick, typ, (track[i],)
            i += 1
        else:
            i += 1


def tempo_map(tracks, division):
    changes = []
    for tr in tracks:
        for tick, kind, d in scan(tr):
            if kind == 0xFF and d[0] == 0x51 and len(d[1]) == 3:
                us = (d[1][0] << 16) | (d[1][1] << 8) | d[1][2]
                changes.append((tick, us))
    changes.sort()
    merged = []
    for tick, us in changes:
        if merged and merged[-1][0] == tick:
            merged[-1] = (tick, us)
        else:
            merged.append((tick, us))
    return merged


def tick_to_seconds(tick, tempos, division):
    sec = 0.0
    last = 0
    us = 500000
    for t, u in tempos:
        if tick <= t:
            break
        sec += (t - last) / division * (us / 1_000_000.0)
        last = t
        us = u
    sec += (tick - last) / division * (us / 1_000_000.0)
    return sec


def celesta_track(tracks):
    for tr in tracks:
        name = ""
        program = None
        for tick, kind, d in scan(tr):
            if kind == 0xFF and d[0] == 0x03:
                name = d[1].decode("latin-1").strip()
            elif kind == 0xC0:
                program = d[0]
        if "CELESTA" in name.upper() or program == 8:
            return tr
    sys.exit("no CELESTA track found in the MIDI")


def notes_of(track):
    pending = {}
    out = []
    for tick, kind, d in scan(track):
        if kind == 0x90 and d[1] > 0:
            pending.setdefault(d[0], []).append((tick, d[1]))
        elif kind == 0x80 or (kind == 0x90 and d[1] == 0):
            q = pending.get(d[0])
            if q:
                start, vel = q.pop(0)
                out.append((start, tick, d[0], vel))
    for note, q in pending.items():          # unterminated notes: let them ring out
        for start, vel in q:
            out.append((start, start, note, vel))
    out.sort()
    return out


def main():
    root = Path(__file__).resolve().parents[1]
    mids = sorted(glob.glob(str(root / "*.mid")))
    if not mids:
        sys.exit("no *.mid file in the app root")
    path = Path(mids[0])

    tracks, division = parse(path)
    tempos = tempo_map(tracks, division)
    raw = notes_of(celesta_track(tracks))
    if not raw:
        sys.exit("the CELESTA track has no notes")

    first = tick_to_seconds(raw[0][0], tempos, division)
    events = []
    last_end = 0.0
    for start_tick, end_tick, note, vel in raw:
        start = tick_to_seconds(start_tick, tempos, division)
        if start < first - 1e-6 or start >= WINDOW_END_S:
            continue
        stop = tick_to_seconds(end_tick, tempos, division)
        dur_ms = max(MIN_LEN_MS, int(round((stop - start) * 1000.0)))
        t_ms = int(round((start - first) * 1000.0))
        events.append((t_ms, note, vel, dur_ms))
        last_end = max(last_end, (start - first) + dur_ms / 1000.0)

    events.sort()
    loop_s = max(WINDOW_END_S - first, last_end) + TAIL_S

    out = root / "firmware" / "physical-drummer" / "demo_data.h"
    with out.open("w", newline="\n") as f:
        f.write("/* Generated by tools/make_demo.py from %s.\n" % path.name)
        f.write(" * Tchaikovsky, Dance of the Sugar Plum Fairy -- public domain.\n")
        f.write(" * The CELESTA part, first A-B-A theme statement.  Do not edit by hand. */\n")
        f.write("#ifndef DEMO_DATA_H\n#define DEMO_DATA_H\n\n")
        f.write("typedef struct { int t_ms, note, vel, len_ms; } demo_note;\n\n")
        f.write("static const demo_note DEMO[] = {\n")
        for t_ms, note, vel, dur_ms in events:
            f.write("  { %5d, %3d, %3d, %3d },\n" % (t_ms, note, vel, dur_ms))
        f.write("};\n\n")
        f.write("#define DEMO_COUNT ((int)(sizeof DEMO / sizeof DEMO[0]))\n")
        f.write("#define DEMO_END_S %.2ff\n\n" % loop_s)
        f.write("#endif /* DEMO_DATA_H */\n")

    print("source      :", path.name)
    print("celesta notes in window:", len(events), "of", len(raw))
    print("first note  : %.3f s" % first)
    print("loop length : %.2f s" % loop_s)
    print("wrote       :", out.relative_to(root))


if __name__ == "__main__":
    main()
