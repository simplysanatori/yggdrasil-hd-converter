#!/usr/bin/env python3
"""Writes recipes/lines.tsv: which voice clip of the PC game goes where in which 3DS film. Names, numbers and times only.
  export_lines.py EV.json BANKS VGMSTREAM FILMS OUT.tsv
EV.json: the PC scenes' voice and caption tracks; BANKS: the .sab banks as <Voice|Voice_NE>-<scene>.sab; FILMS: the 3DS game's MOVIE_*.moflex"""
import json, os, struct, subprocess, sys, zlib
ev, banks, vgm, films, out = json.load(open(sys.argv[1])), *sys.argv[2:6]
SCENES = ['A_010_CS_010', 'A_010_CS_020', 'A_010_CS_030', 'A_180_CS_100', 'B_160_CS_090', 'C_010_CS_120', 'C_300_CS_030', 'C_300_CS_050']
LEVEL = {'002': -19.3, '003': -15.9, '004': -18.5, '005': -13.6, '006': -15.8, '010': -14.8}   # English voices as they are, in dB; other languages are brought to it
def clips(folder):
    r = {}
    for s in SCENES:
        f = f'{banks}/{folder}-{s}.sab'; d = open(f, 'rb').read()
        if len(d) < 64: continue
        at = d.find(b'mtrl'); m = struct.unpack_from('<I', d, at + 8)[0]; n = struct.unpack_from('<H', d, m + 4)[0]
        for i in range(n):
            j = json.loads(subprocess.run([vgm, '-I', '-m', '-s', str(i + 1), f], capture_output=True, text=True, check=True).stdout.splitlines()[0])
            assert j['streamInfo']['total'] == n
            name = (j['streamInfo']['name'] or '').split('/')[-1]
            o = m + struct.unpack_from('<I', d, m + 0x10 + 4 * i)[0]
            if name and d[o + 5] == 7: r[name] = (f'JackGame/Content/Sounds/{folder}/CS/VO_{s}/SWAV_VO_{s}', i, j['numberOfSamples'], j['numberOfSamples'] / j['sampleRate'])
    alias = {}
    for k in r:
        for x in k.split(';'): alias.setdefault(x.strip(), k)
    alias.update({k: k for k in r}); return {a: r[k] for a, k in alias.items()}
rows = ['# film\tname in the 3DS game\tsize\tcrc32\tlevel in dB']
for f, l in LEVEL.items():
    d = open(f'{films}/MOVIE_{f}.moflex', 'rb').read(); rows.append(f'film\t{f}\tmovie/MOVIE_{f}.moflex\t{len(d)}\t{zlib.crc32(d):08x}\t{l}')
rows.append('# line\tlanguage\tfilm\tseconds\tvolume\tPC file\tclip\tsamples')
for lang, folder, flag in (('en', 'Voice_NE', 'EnableByEn'), ('jp', 'Voice', 'EnableByJp')):
    C = clips(folder)
    for f in LEVEL:
        v = [(t, n.replace('SWAV_', ''), g) for fl, tr in ev[f]['v'] if fl.get(flag, True) for t, d, g, n, b, _ in tr]
        whole = [(t, t + C[n][3]) for t, n, g in v if n.endswith('_edit')]
        cap = next((c for fl, c in ev[f]['cap'] if fl.get(flag, True)), [])
        v += [(t, i.strip(':'), 1) for t, i in cap if i != 'None' and not any(a - .05 <= t < b - .3 for a, b in whole)]   # a caption inside a whole-scene clip is already spoken
        missing = [n for _, n, _ in v if n not in C]
        if missing: print(lang, f, 'no voice for', len(missing), 'of', len(v), missing[:3]); 
        if missing: continue
        rows += [f'line\t{lang}\t{f}\t{t:g}\t{g:g}\t{C[n][0]}\t{C[n][1]}\t{C[n][2]}' for t, n, g in sorted(v)]
open(out, 'w').write('\n'.join(rows) + '\n'); print(len(rows) - 8, 'lines')
