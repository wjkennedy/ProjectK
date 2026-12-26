"""Verify the two saved Notes takes and optionally export selected LCD frames."""
import hashlib
from pathlib import Path
import sys

root = Path(__file__).resolve().parents[2]
take = root / 'build/ink.1RH08R'
out = Path(sys.argv[1]) if len(sys.argv) == 2 else None
if out:
    out.mkdir(parents=True)


def verified(path, digest):
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f'Unexpected input {path}')
    return data


def frames(name, digest, indices):
    raw = verified(take / (name + '.raw'), digest)
    result = {}
    for i in indices:
        pixels = raw[i * 76800:(i + 1) * 76800].hex()
        result[i] = pixels
        if out:
            gray = bytes(int(x, 16) * 17 for x in pixels)
            (out / f'{name}-{i}.pgm').write_bytes(b'P5\n480 320\n255\n' + gray)
    return result


verified(take / '747129', '5d374ee71773fec7830f02540ff0be49dc747e458359b5ba81266fb88a872635')
verified(Path(__file__).parent / 'fixtures/smile.txt', '41cd52a2ec5e48144cd6f998f99de551fd4487fd83ad4892e67f6249f5c6783c')
script = verified(Path(__file__).parent / 'fixtures/recognition.txt', '8e932b9015dd8be21ab8f885ba6bf06e1e62553ee118d81eababa2935df73364')
assert script == (take / 'session.txt').read_bytes()
s = frames('smile', 'f40a6d5ad4f5c6d3c75d4b5a404d7638eb2eabe26e67ced36ce798493ab5fab6',
           [49, 105, 152, 165, 201, 234, 291, 292, 350, 351])
for base, i in [(234, 291), (234, 292), (292, 350), (292, 351)]:
    points = [(j % 480, j // 480) for j, (a, b) in enumerate(zip(s[base], s[i])) if b < a]
    x, y = zip(*points)
    print('S1', i, (min(x), min(y)), (max(x), max(y)))
h = frames('session', '148ed85192c12de83386378f4260288af595c9d27e6f0d8d05d99e83619583ce',
           [41, 70, *range(156, 176), 247, 299])
assert all(h[i] == h[156] for i in range(157, 175)) and h[175] != h[156]
print('H1 first change after pen-up at 156 is frame 175')
