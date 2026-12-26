#!/usr/bin/env python3
"""Fails when the repo or a built program holds anything that looks like game art or a private path.
  check_no_art.py [program ...]"""
import math, os, re, subprocess, sys, zlib
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); bad = []
files = subprocess.run(['git', '-C', root, 'ls-files', '-co', '--exclude-standard', '-z'], check=True, capture_output=True, text=True).stdout.split('\0')[:-1]
history = subprocess.run(['git', '-C', root, 'log', '--all', '--name-only', '--format='], capture_output=True, text=True).stdout.split('\n')
OK = re.compile(r'(\.(cpp|c|h|py|md|txt|cmake|tsv)|LICENSE|\.gitignore)$')
MAGIC = {b'DDS |': 'DDS', b'\xff\xd8\xff\xe0': 'JPEG', b'GIF89a': 'GIF', b'BCH\0\x07': 'BCH', b'FLIM\xff\xfe\x14': 'FLIM', b'SARC\x14\0': 'SARC', b'\xc1\x83\x2a\x9e': 'Unreal asset', b'RIFF': 'RIFF', b'NCCH\0': 'NCCH', b'sabf\x02': 'voice bank', b'HCA\0\x02': 'HCA sound', b'\xc8\xc3\xc1\0\x02': 'HCA sound', b'L2\xaa\xab': 'film'}
def entropy(b): n = [0] * 256; [n.__setitem__(x, n[x] + 1) for x in b]; return -sum(c / len(b) * math.log2(c / len(b)) for c in n if c)
def look(name, d):
    for m in re.finditer(rb'\x89PNG\r\n\x1a\n', d):     # the program writes PNG files, so the bare mark is fine; a real header has a valid check sum
        h = d[m.end():m.end() + 25]
        if len(h) == 25 and zlib.crc32(h[4:21]) == int.from_bytes(h[21:], 'big'): bad.append(f'{name}: PNG data')
    for m, k in MAGIC.items():
        if m in d: bad.append(f'{name}: {k} data')
    if re.search(rb'/home/\w|/Users/\w|/mnt/\w|[A-Z]:\\Users', d): bad.append(f'{name}: a private path')
for f in sorted(set(files) | {h for h in history if h}):
    if not OK.search(f): bad.append(f'{f}: unexpected kind of file')
total = 0
for f in files:
    d = open(os.path.join(root, f), 'rb').read(); total += len(d)
    if b'\0' in d: bad.append(f'{f}: not text')
    if not f.startswith('third_party/') and f != 'tools/check_no_art.py': look(f, d)
N = r'-?\d+(\.\d+)?'; ROW = re.compile(rf'[0-9A-F]{{16}}\t\d+\t\d+\t\d+\t[\w./]{{1,64}}\t[\w./?]{{1,64}}\t[\w./]{{1,128}}\t\d+\t\d+\t(item|face|mask)(\t{N}){{10}}')
rows = [l for l in open(os.path.join(root, 'recipes/recipes.tsv')).read().split('\n') if l and l[0] != '#']
for l in rows:
    if not ROW.fullmatch(l) or len(l) > 400: bad.append('recipes: odd line ' + l[:60])
LINE = re.compile(r'film\t\d{3}\tmovie/MOVIE_\d{3}\.moflex\t\d+\t[0-9a-f]{8}\t-[\d.]+|line\t(en|jp)\t\d{3}\t[\d.]+\t[\d.]+\t[\w/]{1,128}\t\d+\t\d+')
for l in open(os.path.join(root, 'recipes/lines.tsv')).read().split('\n'):
    if l and l[0] != '#' and not LINE.fullmatch(l): bad.append('lines: odd line ' + l[:60])
size = os.path.getsize(os.path.join(root, 'recipes/recipes.tsv')); print(f'{len(files)} files, {total} bytes; {len(rows)} recipes, {size} bytes, {size / len(rows):.0f} per picture')
for p in sys.argv[1:]:
    d = open(p, 'rb').read(); look(p, d)
    e = [entropy(d[i:i + 4096]) for i in range(0, len(d) - 4096, 4096)]; print(f'{p}: {len(d)} bytes, busiest 4 KB block {max(e):.2f} bits per byte (packed art is over 7.8)')
    if max(e) > 7.6: bad.append(f'{p}: a block of packed data')
print('\n'.join(bad) or 'no art found'); sys.exit(bool(bad))
