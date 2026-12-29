"""docs/bot-ai.md -> docs/bot-ai.pdf, com o Chromium. So entende o Markdown que esse texto usa."""
import re, html, subprocess, os
md=open('docs/bot-ai.md').read(); out=[]; L=md.split('\n'); i=0
def inl(t):
    t=html.escape(t,quote=False); t=re.sub(r'!\[(.*?)\]\((.*?)\)',r'<figure><img src="\2" alt="\1"></figure>',t)
    t=re.sub(r'`(.+?)`',r'<code>\1</code>',t); return re.sub(r'\*\*(.+?)\*\*',r'<b>\1</b>',t)
while i<len(L):
    l=L[i]
    if m:=re.match(r'(#+) (.*)',l): out.append('<h%d>%s</h%d>'%(len(m[1]),inl(m[2]),len(m[1])))
    elif l.startswith('|'):
        rows=[]
        while i<len(L) and L[i].startswith('|'): rows.append([inl(c.strip()) for c in L[i].strip('|').split('|')]); i+=1
        out.append('<table><tr>'+''.join('<th>%s</th>'%c for c in rows[0])+'</tr>'+''.join('<tr>'+''.join('<td>%s</td>'%c for c in r)+'</tr>' for r in rows[2:])+'</table>'); continue
    elif l.startswith('- '):
        out.append('<ul>')
        while i<len(L) and L[i].startswith('- '): out.append('<li>%s</li>'%inl(L[i][2:])); i+=1
        out.append('</ul>'); continue
    elif l.startswith('!'): out.append(inl(l))
    elif l: out.append('<p>%s</p>'%inl(l))
    i+=1
css='''@page{size:A4;margin:17mm 17mm 16mm}body{font:10.5pt/1.5 "Noto Sans","DejaVu Sans",sans-serif;color:#20262e;margin:0}h1{font-size:21pt;margin:0 0 8pt}h2{font-size:14.5pt;margin:17pt 0 5pt;color:#1d4f9c}h3{font-size:11.5pt;margin:12pt 0 4pt}h1,h2,h3{break-after:avoid;line-height:1.25}
p{margin:0 0 7pt;orphans:3;widows:3}p:has(+figure){break-after:avoid}figure{margin:6pt 0 11pt;text-align:center;break-inside:avoid}img{max-width:100%;max-height:106mm}img[src*="body_steal"]{max-height:62mm}img[src*="ambush"]{max-height:52mm}img[src*="race_rival"]{max-height:36mm}
table{border-collapse:collapse;width:100%;margin:6pt 0 10pt;font-size:9.5pt;break-inside:avoid}th,td{border-bottom:1px solid #cfd5dc;padding:4pt 6pt;text-align:left}th{background:#eef3fb}code{font:9pt "DejaVu Sans Mono",monospace}li{margin-bottom:3pt}'''
open('docs/_bot-ai.html','w').write('<!doctype html><html lang=en><meta charset=utf-8><title>How the MSX Adventure bots think</title><style>%s</style>%s'%(css,'\n'.join(out)))
f=os.path.abspath('docs/_bot-ai.html')
subprocess.run(['chromium','--headless','--disable-gpu','--no-pdf-header-footer','--print-to-pdf='+os.path.abspath('docs/bot-ai.pdf'),'file://'+f],check=True,stderr=subprocess.DEVNULL); os.remove(f)
