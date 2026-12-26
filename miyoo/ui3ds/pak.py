# pak.py - data folder for the game, from the extracted official 3DS release (build/rel/all).
import os, shutil, struct, sys
src, out = sys.argv[1], sys.argv[2]
os.makedirs(out + '/gfx', exist_ok=True); os.makedirs(out + '/snd', exist_ok=True)
for f in os.listdir(src + '/gfx'): shutil.copyfile(f'{src}/gfx/{f}', f'{out}/gfx/{f}')
for f in os.listdir(src + '/snd'):
    if not f.endswith('.json'): shutil.copyfile(f'{src}/snd/{f}', f'{out}/snd/{f}')
for f in ('credits.txt', 'credits_en.txt'): shutil.copyfile(f'{src}/{f}', f'{out}/{f}')
names = sorted(os.listdir(src + '/spr'))
at = 8 + 24 * len(names); idx = b''; 
with open(out + '/spr.pak', 'wb') as o:
    for n in names:
        s = os.path.getsize(f'{src}/spr/{n}'); assert len(n) <= 16
        idx += struct.pack('<16sII', n.encode(), at, s); at += s
    o.write(b'PKA1' + struct.pack('<I', len(names)) + idx)
    for n in names: o.write(open(f'{src}/spr/{n}', 'rb').read())
print(len(names), 'sprite files,', at, 'bytes')
