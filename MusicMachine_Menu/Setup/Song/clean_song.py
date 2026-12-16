# Gives every part of the song its own MIDI channel, the right instrument sound and its own volume.
#   python clean_song.py in.mid out.mid
# The song was written for 5 MIDI ports. Windows plays everything on one port, so parts shared channels and
# overwrote each other's sounds. Notes, times, track names and track order stay exactly the same,
# because the game builds its lanes from them.
import sys

#          volume, pan, and how much harder the notes are played. (0 to 127; pan 64 = middle). Players' parts first.
# Set by recording every part on Windows' own MIDI player and measuring how well it stands out from the rest.
MIX = { 'Glockenspiel': (127, 78, 1.8), 'Ondes Martenot': (66, 64), 'Grand Piano': (127, 52, 1.2), 'Violins': (119, 46),
        'Violas': (119, 80), 'Classical Guitar': (118, 76), '5-str. Electric Bass': (110, 64), 'Electric Guitar': (100, 50),
        'DRUMS': (106, 64),
        'Crotales': (51, 92), 'Echoes Synthesizer': (76, 36, 1.2), 'Electric Piano': (64, 42), 'Kalimba': (90, 34),
        'Harp': (80, 90), 'Trombone': (82, 70), 'Violoncellos': (118, 84) }
OTHER = (76, 64)

d = open(sys.argv[1], 'rb').read()

def vlq(q):
    v = 0
    while True:
        b = d[q]; q += 1; v = v << 7 | b & 127
        if b < 128: return v, q

def put(v):
    out = [v & 127]; v >>= 7
    while v: out.insert(0, v & 127 | 128); v >>= 7
    return bytes(out)

# ---- read every track: (tick, kind, data)
tracks = []; p = 8 + int.from_bytes(d[4:8], 'big')
while p + 8 <= len(d):
    n = int.from_bytes(d[p + 4:p + 8], 'big'); q = p + 8; end = q + n; t = st = 0; ev = []; name = ''
    assert d[p:p + 4] == b'MTrk'; p = end
    while q < end:
        dt, q = vlq(q); t += dt; b = d[q]
        if b == 255:
            kind = d[q + 1]; l, q = vlq(q + 2); ev.append((t, 'meta', kind, d[q:q + l]))
            if kind == 3 and not name: name = d[q:q + l].decode('latin1')
            q += l; continue
        if b in (0xF0, 0xF7): l, q = vlq(q + 1); ev.append((t, 'sysex', b, d[q:q + l])); q += l; continue
        if b & 128: st = b; q += 1
        k = 1 if st & 240 in (0xC0, 0xD0) else 2
        ev.append((t, 'midi', st, d[q:q + k])); q += k
    tracks.append((name, ev))

# ---- which parts play, on which channel, with which sound
def key(name, ch): return 'DRUMS' if ch == 9 else name.split(' (')[0].strip()
parts, sound = [], {}
for name, ev in tracks:
    port = next((e[3][0] for e in ev if e[1] == 'meta' and e[2] == 0x21), 0)
    used = {e[2] & 15 for e in ev if e[1] == 'midi' and e[2] & 240 == 0x90 and e[3][1]}
    for ch in sorted(used):
        k = key(name, ch)
        if k not in parts: parts.append(k)
        for e in ev:
            if e[1] == 'midi' and e[2] == 0xC0 | ch: sound.setdefault(k, e[3][0])
    assert len(used) <= 1, name + ' plays on several channels'
pitched = [k for k in parts if k != 'DRUMS']
assert len(pitched) <= 15, f'{len(pitched)} parts, but a MIDI file only has room for 15 and the drums'
free = [c for c in range(16) if c != 9]
# Windows' synth runs out of voices in busy moments and drops the last channels first: players' parts go first.
ORDER = ['5-str. Electric Bass', 'Violas', 'Violins', 'Classical Guitar', 'Grand Piano', 'Glockenspiel', 'Ondes Martenot', 'Violoncellos',
         'Trombone', 'Harp', 'Kalimba', 'Electric Piano', 'Echoes Synthesizer', 'Crotales']
pitched.sort(key=lambda k: ORDER.index(k) if k in ORDER else len(ORDER) - 2.5)
channel = {k: free[i] for i, k in enumerate(pitched)}; channel['DRUMS'] = 9

# ---- write it again
out = bytearray(d[:8 + int.from_bytes(d[4:8], 'big')]); done = set()
for name, ev in tracks:
    used = {e[2] & 15 for e in ev if e[1] == 'midi' and e[2] & 240 == 0x90 and e[3][1]}
    body = bytearray(); last = 0
    def add(t, data):
        global last
        body.extend(put(t - last) + data); last = t
    k = key(name, next(iter(used))) if used else None
    if k and k not in done:
        done.add(k); c = channel[k]; vol, pan = MIX.get(k, OTHER)[:2]
        add(0, bytes([0xB0 | c, 121, 0])); add(0, bytes([0xC0 | c, 0 if k == 'DRUMS' else sound[k]]))
        add(0, bytes([0xB0 | c, 7, vol])); add(0, bytes([0xB0 | c, 10, pan])); add(0, bytes([0xB0 | c, 91, 0])); add(0, bytes([0xB0 | c, 93, 0]))
    for t, what, a, data in ev:
        if what == 'meta':
            if a != 0x21: add(t, bytes([255, a]) + put(len(data)) + data)     # 0x21 = the MIDI port
        elif what == 'sysex': add(t, bytes([a]) + put(len(data)) + data)
        elif used and a & 15 in used and a & 240 in (0x80, 0x90, 0xE0, 0xA0):
            if a & 240 == 0x90 and data[1]: data = bytes([data[0], max(1, min(127, round(data[1] * (MIX.get(k, OTHER) + (1,))[2])))])
            add(t, bytes([a & 240 | channel[k]]) + data)
    out += b'MTrk' + len(body).to_bytes(4, 'big') + body
open(sys.argv[2], 'wb').write(out)
for k in parts: print(f'{k:22} channel {channel[k] + 1:2}  sound {sound.get(k, 0):3}  volume {MIX.get(k, OTHER)[0]}')
