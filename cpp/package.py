# python package.py <repository folder> <output folder>: makes the two downloads, the Windows zip and the Linux tar.gz
import sys,os,zipfile,tarfile,io,time
R,O=sys.argv[1:3]; os.makedirs(O,exist_ok=True)
rd=lambda p:open(os.path.join(R,p),'rb').read()
lf=lambda b:b.replace(b'\r\n',b'\n'); crlf=lambda b:lf(b).replace(b'\n',b'\r\n')
common=[('openlogbook.exe',rd('openlogbook.exe')),('libsqlite3-0.dll',rd('libsqlite3-0.dll'))]
if os.path.exists(R+'/cpp/res/README-Windows.txt'):
    with zipfile.ZipFile(O+'/OpenLogBook-Windows.zip','w',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
        for n,b in common+[('README.txt',crlf(rd('cpp/res/README-Windows.txt'))),('LICENSE.txt',crlf(rd('LICENSE')))]: z.writestr('OpenLogBook/'+n,b)
with tarfile.open(O+'/OpenLogBook-Linux.tar.gz','w:gz') as t:
    fs=common+[('openlogbook.sh',lf(rd('linux/openlogbook.sh'))),('openlogbook.png',rd('linux/openlogbook.png')),('LICENSE.txt',lf(rd('LICENSE')))]
    if os.path.exists(R+'/linux/README.txt'): fs.append(('README.txt',lf(rd('linux/README.txt'))))
    for n,b in fs:
        i=tarfile.TarInfo('OpenLogBook/'+n); i.size=len(b); i.mtime=int(time.time()); i.mode=0o755 if n.endswith('.sh') else 0o644; t.addfile(i,io.BytesIO(b))
print(os.listdir(O))
