# Sends the files of dist/PPSA84160 that changed. Run from the project folder: PS5_HOST=... python3 tools/console/put_app.py  [ANOTHER_APP_FOLDER]
from put import *
Path('build/verify').mkdir(parents=True,exist_ok=True)
import sys
src=Path(sys.argv[1] if len(sys.argv)>1 else 'dist/PPSA84160'); D='/data/homebrew/'+src.name; f=conn(); same=sent=bad=0
for d in sorted({str(x.parent.relative_to(src)) for x in src.rglob('*') if x.is_file()}): mkdirs(f,D if d=='.' else f'{D}/{d}')
for x in sorted(p for p in src.rglob('*') if p.is_file()):
    r=str(x.relative_to(src)); data=x.read_bytes(); t=f'{D}/{r}'
    signed=data[:4] in (b'\x4f\x15\x3d\x1d',b'\x54\x14\xf5\xee')
    if not signed and get(f,t)==data: same+=1; continue
    put(f,data,t); sent+=1; back=get(f,t); print('sent',r,len(data),'signed' if signed else '')
    if signed: Path('build/verify/'+x.name+'.back').write_bytes(back)
    elif back!=data: bad+=1; print('DIFFERENT',r)
print(same,'already identical,',sent,'sent,',bad,'different')
