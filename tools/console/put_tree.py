# Sends a folder's files to a folder on the console and compares them afterwards.
# PS5_HOST=... python3 tools/console/put_tree.py FOLDER /data/rs3-native     Other files there are left alone.
import sys
from put import *
src=Path(sys.argv[1]); D=sys.argv[2].rstrip('/')
assert src.is_dir() and D.startswith('/data/rs3-native')
f=conn(); files=[x for x in sorted(src.rglob('*')) if x.is_file()]
for d in sorted({str(x.parent.relative_to(src)) for x in files}): mkdirs(f,D if d=='.' else f'{D}/{d}')
bad=0
for x in files:
    t=f'{D}/{x.relative_to(src)}'; put(f,x.read_bytes(),t)
    if get(f,t)!=x.read_bytes(): bad+=1; print('DIFFERENT',t)
print(len(files),'files sent,',bad,'different')
