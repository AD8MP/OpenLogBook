# starthere.page(folder of the repository, version): the group "Start here" of the User's Guide (cpp/res/guide.txt) as one web page with its pictures inside.
# package.py puts it in the zips as "Start Here.htm".
import base64,html,os,re

CSS="""
:root{color-scheme:light dark;--bg:#fff;--ink:#1d2430;--soft:#5a6472;--line:#d5dbe3;--link:#0b5cad;--box:#f3f6fa;--note:#0b5cad;--tip:#1d7a3e;--warn:#b3261e}
@media(prefers-color-scheme:dark){:root{--bg:#171b21;--ink:#e6eaf0;--soft:#a3adba;--line:#37404c;--link:#7db8f5;--box:#20262e;--note:#7db8f5;--tip:#74cf93;--warn:#ff9a90}}
body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.55 "Segoe UI",system-ui,sans-serif}
main{max-width:860px;margin:0 auto;padding:28px 20px 60px}
h1{font-size:30px;margin:0 0 4px}h2{font-size:24px;margin:44px 0 10px;padding-top:14px;border-top:1px solid var(--line)}h3{font-size:18px;margin:26px 0 8px}
a{color:var(--link)}.sub{color:var(--soft);margin:0 0 18px}nav{background:var(--box);padding:12px 20px;border-radius:6px}nav ol{margin:4px 0;padding-left:22px}
figure{margin:16px 0}img{max-width:100%;height:auto;border:1px solid var(--line)}figcaption{color:var(--soft);font-size:14px}
table{border-collapse:collapse;width:100%;margin:10px 0}th,td{text-align:left;vertical-align:top;padding:6px 12px 6px 0;border-bottom:1px solid var(--line);overflow-wrap:anywhere}th{width:32%;font-weight:600}
li{margin:4px 0}code{font-family:Consolas,monospace}
.box{border-left:4px solid var(--note);background:var(--box);padding:8px 14px;margin:14px 0}.box b:first-child{color:var(--note)}
.tip{border-color:var(--tip)}.tip b:first-child{color:var(--tip)}.warning{border-color:var(--warn)}.warning b:first-child{color:var(--warn)}
@media print{h2,h3{break-after:avoid}figure,tr,.box{break-inside:avoid}}
"""
# Words that are only true inside the program's guide window. page() stops when one is no longer in guide.txt.
SWAP=[("read the topics of this group in order, and then **Logging a contact**. Look up the rest when you need it.",
       "read this page in order. Everything else is in the program, in **Help > User's Guide**. Go on there with **Logging a contact**. When this page names a topic it does not have, look for it there."),
      ("## How to use this guide","## The User's Guide in the program"),
      ("**F1** opens this guide from the main window","**F1** opens the guide from the main window"),
      ("## How to read it","## How to read this page"),
      ("unless this guide says otherwise","unless this page says otherwise"),
      ("If you use the .zip file instead,","If you use **OpenLogBook-Windows.zip** instead, which has no setup program,"),
      ("as this guide describes","as this page describes")]

def page(root,version):
    src=open(os.path.join(root,'cpp/res/guide.txt'),encoding='utf-8').read().replace('\r\n','\n')
    text=re.search(r'^= Start here\n(.*?)(?=^= )',src,re.S|re.M).group(1).replace('{VERSION}',version)
    for a,b in SWAP:
        if text.count(a)!=1: raise SystemExit('starthere.py: not once in guide.txt: '+a)
        text=text.replace(a,b)
    topics=re.findall(r'^# (.+)$',text,re.M); ident=lambda t:re.sub(r'\W+','-',t.lower()).strip('-')
    def inline(s):
        s=re.sub(r'`(.+?)`',r'<code>\1</code>',html.escape(s,quote=False))
        s=re.sub(r'\*\*(.+?)\*\*',lambda m:f'<a href="#{ident(m[1])}">{m[1]}</a>' if m[1] in topics else f'<b>{m[1]}</b>',s)
        return re.sub(r'(?<![\w/])github\.com/AD8MP/OpenLogBook(/\w+)?',lambda m:f'<a href="https://{m[0]}">{m[0]}</a>',s)
    out=[]; opened=None
    def block(tag,attr=''):          # closes the list or table that is open and opens another one
        nonlocal opened
        if opened==tag: return
        if opened: out.append(f'</{opened}>')
        if tag: out.append(f'<{tag}{attr}>')
        opened=tag
    for l in text.split('\n'):
        if not l.strip(): block(None); continue
        if m:=re.match(r'!\[(\w+)\|(.+)\]$',l):
            block(None); pic=base64.b64encode(open(os.path.join(root,'cpp/res/guide',m[1]+'.png'),'rb').read()).decode()
            out.append(f'<figure><img src="data:image/png;base64,{pic}" alt="{html.escape(m[2])}"><figcaption>{inline(m[2])}</figcaption></figure>')
        elif m:=re.match(r'!(note|tip|warning) \| (.+)$',l): block(None); out.append(f'<div class="box {m[1]}"><b>{m[1].capitalize()}:</b> {inline(m[2])}</div>')
        elif m:=re.match(r'## (.+)$',l): block(None); out.append(f'<h3>{inline(m[1])}</h3>')
        elif m:=re.match(r'# (.+)$',l): block(None); out.append(f'<h2 id="{ident(m[1])}">{inline(m[1])}</h2>')
        elif m:=re.match(r'@(.+?) \| (.+)$',l): block('table'); out.append(f'<tr><th scope="row">{inline(m[1])}</th><td>{inline(m[2])}</td></tr>')
        elif m:=re.match(r'- (.+)$',l): block('ul'); out.append(f'<li>{inline(m[1])}</li>')
        elif m:=re.match(r'(\d+)\. (.+)$',l): block('ol',f' start="{m[1]}"'); out.append(f'<li>{inline(m[2])}</li>')
        elif l[0] in '!@#=': raise SystemExit('starthere.py: cannot read this line: '+l)
        else: block(None); out.append(f'<p>{inline(l)}</p>')
    block(None)
    toc=''.join(f'<li><a href="#{ident(t)}">{html.escape(t)}</a></li>' for t in topics)
    return ('<!DOCTYPE html>\n<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">'
        f'<title>OpenLogBook - Start here</title><style>{CSS}</style></head><body><main>\n<h1>OpenLogBook: Start here</h1>\n<p class="sub">Version {version}. The first part of the User\'s Guide.</p>\n'
        f'<nav><ol>{toc}</ol></nav>\n'+'\n'.join(out)+'\n</main></body></html>\n').encode()
