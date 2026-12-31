# Sends the player's own game files, made by tools/prepare-data.sh, to /data/OpenWheels.
# PS5_HOST=... python3 tools/console/put_data.py [FOLDER]      Saves and settings on the console are left alone.
import sys
from put import *
src=Path(sys.argv[1] if len(sys.argv)>1 else 'build/data/OpenWheels'); D='/data/OpenWheels'; f=conn()
parts=('assets','generated','ios','levels','gametext.tsv','soundlist.tsv')
files=[x for p in parts for x in ([src/p] if (src/p).is_file() else sorted((src/p).rglob('*'))) if x.is_file()]
there={}
def size(t):
    try: return f.size(t)
    except error_perm: return None
for d in sorted({str(x.parent.relative_to(src)) for x in files}): mkdirs(f,D if d=='.' else f'{D}/{d}')
sent=0
for n,x in enumerate(files,1):
    t=f'{D}/{x.relative_to(src)}'
    if size(t)!=x.stat().st_size: put(f,x.read_bytes(),t); sent+=1
    if n%250==0: print(n,'of',len(files),flush=True)
bad=[x for x in files if get(f,f'{D}/{x.relative_to(src)}')!=x.read_bytes()]
print(len(files),'files,',sent,'sent,',len(bad),'different',*bad[:5])
