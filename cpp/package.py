# python package.py <repository folder> <output folder>: makes the Windows zip and the Linux tar.gz, copies the installer (cpp/installer/build.bat makes it),
# and in <output folder>/contests one zip for each contest module and one with all the state QSO parties, for the release contest-modules
import sys,os,zipfile,tarfile,io,time
R,O=sys.argv[1:3]; os.makedirs(O,exist_ok=True)
rd=lambda p:open(os.path.join(R,p),'rb').read()
lf=lambda b:b.replace(b'\r\n',b'\n'); crlf=lambda b:lf(b).replace(b'\n',b'\r\n')
common=[('openlogbook.exe',rd('openlogbook.exe')),('libsqlite3-0.dll',rd('libsqlite3-0.dll'))]
if os.path.exists(R+'/cpp/res/README-Windows.txt'):
    with zipfile.ZipFile(O+'/OpenLogBook-Windows.zip','w',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
        for n,b in common+[('README.txt',crlf(rd('cpp/res/README-Windows.txt'))),('LICENSE.txt',crlf(rd('LICENSE'))),('THIRD-PARTY-NOTICES.txt',crlf(rd('THIRD-PARTY-NOTICES.txt')))]: z.writestr('OpenLogBook/'+n,b)
with tarfile.open(O+'/OpenLogBook-Linux.tar.gz','w:gz') as t:
    fs=common+[('openlogbook.sh',lf(rd('linux/openlogbook.sh'))),('openlogbook.png',rd('linux/openlogbook.png')),('LICENSE.txt',lf(rd('LICENSE'))),('THIRD-PARTY-NOTICES.txt',lf(rd('THIRD-PARTY-NOTICES.txt')))]
    if os.path.exists(R+'/linux/README.txt'): fs.append(('README.txt',lf(rd('linux/README.txt'))))
    for n,b in fs:
        i=tarfile.TarInfo('OpenLogBook/'+n); i.size=len(b); i.mtime=int(time.time()); i.mode=0o755 if n.endswith('.sh') else 0o644; t.addfile(i,io.BytesIO(b))
import re
ver=re.search(r'FileVersion", "([^"]+)"',rd('cpp/res/openlogbook.rc').decode()).group(1); setup=f'OpenLogBook-Setup-{ver}.exe'
open(O+'/'+setup,'wb').write(rd(setup))   # stops here if it was not built for this version
os.makedirs(O+'/contests',exist_ok=True); parties=[]
for n in sorted(os.listdir(R+'/contest')) if os.path.isdir(R+'/contest') else []:
    if not n.endswith('.dll'): continue
    name=n[:-4]; ver=re.search(r'VER_TEXT "([^"]+)"',rd('cpp/contest/'+name+'.rc').decode()).group(1)
    party=b'GROUP' in rd('cpp/contest/'+name+'.rc'); need='1.65.0' if 'Field Day' in name else '1.67.0'; menu='State QSO Parties > ' if party else ''
    txt=f"""{name} {ver} - contest module for OpenLogBook ({need} or newer)

1. Close OpenLogBook.
2. Copy "{n}" to the folder "contest" beside openlogbook.exe. Make the folder if it is not there.
3. Start OpenLogBook and choose Contest > {menu}{name}.

Help > User guide has a topic about it. Your contest logs are kept when you update or remove the module.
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

Help > User guide has a topic about each. Your contest logs are kept when you update or remove a module.
https://github.com/AD8MP/OpenLogBook
"""
    with zipfile.ZipFile(O+'/contests/OpenLogBook-All-State-QSO-Parties.zip','w',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
        for n in parties: z.writestr(n,rd('contest/'+n))
        for a,b in [('README.txt',crlf(txt.encode())),('LICENSE.txt',crlf(rd('LICENSE'))),('THIRD-PARTY-NOTICES.txt',crlf(rd('THIRD-PARTY-NOTICES.txt')))]: z.writestr(a,b)
# in <output folder>/radio-help one zip for each radio, for the release radio-help: our own text and drawings only, never a maker's PDF
H=R+'/cpp/help'; os.makedirs(O+'/radio-help',exist_ok=True)
for n in sorted(os.listdir(H)):
    if not os.path.exists(f'{H}/{n}/help.txt'): continue
    t=rd(f'cpp/help/{n}/help.txt'); ver=re.search(r'^version: (\S+)',t.decode(),re.M).group(1); pages='\n'.join('   '+l for l in re.findall(r'^link: (.+?)\r?$',t.decode(),re.M))
    txt=f"""{n} - radio help {ver} for OpenLogBook (1.82.0 or newer)

1. In OpenLogBook choose Help > User guide, the tab Radio setup, and "Open the help folder".
   It is the folder "help" beside openlogbook.exe. Make it if it is not there.
2. Copy the folder "{n}" from this zip into it, so that you have
   help\\{n}\\help.txt
3. Go back to the User guide. It has a tab "{n}".

THE MAKER'S MANUALS (not included: they belong to the maker)
Get them here and save the PDF files in the folder help\\{n}.
Each then has a button in the tab.
{pages}

The text and the drawings are our own and are not from the maker of the radio.
https://github.com/AD8MP/OpenLogBook
"""
    with zipfile.ZipFile(f"{O}/radio-help/OpenLogBook-Radio-Help-{n.replace(' ','-')}-{ver}.zip",'w',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
        for f in sorted(os.listdir(f'{H}/{n}')):
            if f.endswith('.png'): z.writestr(f'{n}/{f}',rd(f'cpp/help/{n}/{f}'))
        for a,b in [(n+'/help.txt',crlf(t)),('README.txt',crlf(txt.encode())),('LICENSE.txt',crlf(rd('LICENSE')))]: z.writestr(a,b)
print(os.listdir(O),os.listdir(O+'/contests'),os.listdir(O+'/radio-help'))
