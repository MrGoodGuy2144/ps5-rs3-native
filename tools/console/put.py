# FTP helpers. PS5_HOST is the console's address.
import io,os
from ftplib import FTP,error_perm
from pathlib import Path
def conn():
    f=FTP(); f.connect(os.environ['PS5_HOST'],int(os.environ.get('FTP_PORT','2121')),timeout=20); f.login('anonymous','x'); f.voidcmd('TYPE I'); return f
def get(f,p):
    b=io.BytesIO()
    try: f.retrbinary('RETR '+p,b.write,262144)
    except error_perm: return None
    return b.getvalue()
def names(f,d):
    l=[]; f.retrlines('LIST '+d,l.append); return {x.split(None,8)[8] for x in l}
def put(f,data,t):
    d,n=t.rsplit('/',1); tmp=f'{d}/.{n}.new'
    f.storbinary('STOR '+tmp,io.BytesIO(data),262144)
    if n in names(f,d): f.sendcmd('DELE '+t)
    f.rename(tmp,t)
def mkdirs(f,d):
    made=''
    for part in d.strip('/').split('/'):
        made+='/'+part
        try: f.mkd(made)
        except error_perm: pass   # already there
