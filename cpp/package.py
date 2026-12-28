# python package.py <repository folder> <output folder>: makes the Windows zip and the Linux tar.gz, copies the installer (cpp/installer/build.bat makes it),
# puts the installer and Start Here.htm (starthere.py makes it from the User's Guide) together in a zip,
# and in <output folder>/contests one zip for each contest module and one with all the state QSO parties, for the release contest-modules
import sys,os,zipfile,tarfile,io,time,re
import starthere
R,O=sys.argv[1:3]; os.makedirs(O,exist_ok=True)
rd=lambda p:open(os.path.join(R,p),'rb').read()
lf=lambda b:b.replace(b'\r\n',b'\n'); crlf=lambda b:lf(b).replace(b'\n',b'\r\n')
ver=re.search(r'FileVersion", "([^"]+)"',rd('cpp/res/openlogbook.rc').decode()).group(1); start=('Start Here.htm',starthere.page(R,ver))
common=[('openlogbook.exe',rd('openlogbook.exe')),('libsqlite3-0.dll',rd('libsqlite3-0.dll'))]
if os.path.exists(R+'/cpp/res/README-Windows.txt'):
    with zipfile.ZipFile(O+'/OpenLogBook-Windows.zip','w',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
        for n,b in common+[start,('README.txt',crlf(rd('cpp/res/README-Windows.txt'))),('LICENSE.txt',crlf(rd('LICENSE'))),('THIRD-PARTY-NOTICES.txt',crlf(rd('THIRD-PARTY-NOTICES.txt')))]: z.writestr('OpenLogBook/'+n,b)
with tarfile.open(O+'/OpenLogBook-Linux.tar.gz','w:gz') as t:
    fs=common+[('openlogbook.sh',lf(rd('linux/openlogbook.sh'))),('openlogbook.png',rd('linux/openlogbook.png')),('LICENSE.txt',lf(rd('LICENSE'))),('THIRD-PARTY-NOTICES.txt',lf(rd('THIRD-PARTY-NOTICES.txt')))]
    if os.path.exists(R+'/linux/README.txt'): fs.append(('README.txt',lf(rd('linux/README.txt'))))
    for n,b in fs:
        i=tarfile.TarInfo('OpenLogBook/'+n); i.size=len(b); i.mtime=int(time.time()); i.mode=0o755 if n.endswith('.sh') else 0o644; t.addfile(i,io.BytesIO(b))
setup=f'OpenLogBook-Setup-{ver}.exe'
open(O+'/'+setup,'wb').write(rd(setup))   # stops here if it was not built for this version
with zipfile.ZipFile(O+'/'+setup[:-4]+'.zip','w',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
    for n,b in [(setup,rd(setup)),start]: z.writestr(n,b)
os.makedirs(O+'/contests',exist_ok=True); parties=[]
for n in sorted(os.listdir(R+'/contest')) if os.path.isdir(R+'/contest') else []:
    if not n.endswith('.dll'): continue
    name=n[:-4]; ver=re.search(r'VER_TEXT "([^"]+)"',rd('cpp/contest/'+name+'.rc').decode()).group(1)
    party=b'GROUP' in rd('cpp/contest/'+name+'.rc'); need='1.65.0' if 'Field Day' in name else '1.67.0'; menu='State QSO Parties > ' if party else ''
    txt=f"""{name} {ver} - contest module for OpenLogBook ({need} or newer)

1. Close OpenLogBook.
2. Copy "{n}" to the folder "contest" beside openlogbook.exe. Make the folder if it is not there.
3. Start OpenLogBook and choose Contest > {menu}{name}.

Help > User's Guide has a topic about it. Your contest logs are kept when you update or remove the module.
https://github.com/AD8MP/OpenLogBook
"""
    with zipfile.ZipFile(f"{O}/contests/OpenLogBook-Contest-{name.replace(' ','-')}-{ver}.zip",'w',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
        for a,b in [(n,rd('contest/'+n)),('README.txt',crlf(txt.encode())),('LICENSE.txt',crlf(rd('LICENSE'))),('THIRD-PARTY-NOTICES.txt',crlf(rd('THIRD-PARTY-NOTICES.txt')))]: z.writestr(a,b)
    if party: parties.append(n)
if parties:
    txt=f"""State QSO parties - {len(parties)} contest modules for OpenLogBook (1.67.0 or newer)

1. Close OpenLogBook.
2. Copy the .dll files you want, or all of them, to the folder "contest" beside openlogbook.exe. Make the folder if it is not there.
3. Start OpenLogBook and choose Contest > State QSO Parties.

Help > User's Guide has a topic about each. Your contest logs are kept when you update or remove a module.
https://github.com/AD8MP/OpenLogBook
"""
    with zipfile.ZipFile(O+'/contests/OpenLogBook-All-State-QSO-Parties.zip','w',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
        for n in parties: z.writestr(n,rd('contest/'+n))
        for a,b in [('README.txt',crlf(txt.encode())),('LICENSE.txt',crlf(rd('LICENSE'))),('THIRD-PARTY-NOTICES.txt',crlf(rd('THIRD-PARTY-NOTICES.txt')))]: z.writestr(a,b)
print(os.listdir(O),os.listdir(O+'/contests'))
