#!/usr/bin/env python3
"""Rellena el guion del Proyecto SE con el contenido del proyecto.
Uso: python3 build.py contenido.json salida.docx
"""
import json, re, shutil, sys, os, struct
from xml.sax.saxutils import escape

SRC = 'un'
cfg = json.load(open(sys.argv[1]))
OUT = sys.argv[2]
WORK = 'build_tmp'
if os.path.exists(WORK): shutil.rmtree(WORK)
shutil.copytree(SRC, WORK)
doc_p = f'{WORK}/word/document.xml'
x = open(doc_p, encoding='utf-8').read()

BODY_W = 8504  # ancho útil (A4 con márgenes 1701)

# --------------------------------------------------------------------------- helpers
def runs(text, bold=False, italic=False, size=23, mono=False, color=None):
    """Admite **negrita** y `código` en línea."""
    out = []
    for part in re.split(r'(\*\*[^*]+\*\*|`[^`]+`)', text):
        if not part: continue
        b, m, t = bold, mono, part
        if part.startswith('**'): b, t = True, part[2:-2]
        elif part.startswith('`'): m, t = True, part[1:-1]
        rpr = ''
        if m: rpr += '<w:rFonts w:ascii="Consolas" w:hAnsi="Consolas" w:cs="Consolas"/>'
        if b: rpr += '<w:b/>'
        if italic: rpr += '<w:i/>'
        if color: rpr += f'<w:color w:val="{color}"/>'
        rpr += f'<w:sz w:val="{size - 2 if m else size}"/>'
        out.append(f'<w:r><w:rPr>{rpr}</w:rPr><w:t xml:space="preserve">{escape(t)}</w:t></w:r>')
    return ''.join(out)

def para(text, size=23, align=None, bold=False, italic=False, after=120, keep=False, color=None):
    ppr = f'<w:spacing w:after="{after}"/>'
    if keep: ppr = '<w:keepNext/>' + ppr
    if align: ppr += f'<w:jc w:val="{align}"/>'
    return f'<w:p><w:pPr>{ppr}</w:pPr>{runs(text, bold=bold, italic=italic, size=size, color=color)}</w:p>'

def bullet(text, size=23):
    # numId 0 no existe: usamos sangría + guion tipográfico, robusto y sin depender del numbering del guion
    return (f'<w:p><w:pPr><w:spacing w:after="60"/><w:ind w:left="567" w:hanging="283"/></w:pPr>'
            f'{runs("–", size=size)}<w:r><w:tab/></w:r>{runs(text, size=size)}</w:p>')

def h3(text):
    return para(f'**{text}**', size=24, after=80, keep=True, color='C00000')

def cell(text, w, header=False, size=19, shade=None):
    sh = f'<w:shd w:val="clear" w:color="auto" w:fill="{shade}"/>' if shade else ''
    if header: sh = '<w:shd w:val="clear" w:color="auto" w:fill="C00000"/>'
    paras = ''.join(
        f'<w:p><w:pPr><w:spacing w:after="0"/></w:pPr>{runs(line, bold=header, size=size, color="FFFFFF" if header else None)}</w:p>'
        for line in str(text).split('\n'))
    b = ''.join(f'<w:{s} w:val="single" w:sz="4" w:space="0" w:color="808080"/>' for s in ('top', 'left', 'bottom', 'right'))
    return f'<w:tc><w:tcPr><w:tcW w:w="{w}" w:type="dxa"/><w:tcBorders>{b}</w:tcBorders>{sh}</w:tcPr>{paras}</w:tc>'

def table(header, rows, widths, size=19):
    assert sum(widths) <= BODY_W, sum(widths)
    grid = ''.join(f'<w:gridCol w:w="{w}"/>' for w in widths)
    out = [f'<w:tbl><w:tblPr><w:tblStyle w:val="Tablaconcuadrcula"/><w:tblW w:w="{sum(widths)}" w:type="dxa"/>'
           f'<w:tblLayout w:type="fixed"/><w:tblCellMar><w:left w:w="80" w:type="dxa"/><w:right w:w="80" w:type="dxa"/></w:tblCellMar>'
           f'<w:tblLook w:val="04A0" w:firstRow="1" w:lastRow="0" w:firstColumn="1" w:lastColumn="0" w:noHBand="0" w:noVBand="1"/></w:tblPr>'
           f'<w:tblGrid>{grid}</w:tblGrid>']
    out.append('<w:tr><w:trPr><w:tblHeader/><w:cantSplit/></w:trPr>' + ''.join(cell(h, w, header=True, size=size) for h, w in zip(header, widths)) + '</w:tr>')
    for i, r in enumerate(rows):
        shade = 'F7F7F7' if i % 2 else None
        out.append('<w:tr><w:trPr><w:cantSplit/></w:trPr>' + ''.join(cell(c, w, size=size, shade=shade) for c, w in zip(r, widths)) + '</w:tr>')
    out.append('</w:tbl>')
    return ''.join(out) + para('', after=60)

# ---- imágenes
rels_p = f'{WORK}/word/_rels/document.xml.rels'
rels = open(rels_p, encoding='utf-8').read()
ct_p = f'{WORK}/[Content_Types].xml'
ct = open(ct_p, encoding='utf-8').read()
for ext, mime in (('png', 'image/png'), ('jpg', 'image/jpeg')):
    if f'Extension="{ext}"' not in ct:
        ct = ct.replace('<Default Extension="xml"', f'<Default Extension="{ext}" ContentType="{mime}"/><Default Extension="xml"', 1)
img_n = [100]

def png_size(p):
    with open(p, 'rb') as f:
        d = f.read(32)
    if d[:8] == b'\x89PNG\r\n\x1a\n':
        return struct.unpack('>II', d[16:24])
    from PIL import Image
    return Image.open(p).size

def image(path, width_cm=15.0, caption=None):
    global rels
    img_n[0] += 1
    n = img_n[0]
    ext = path.rsplit('.', 1)[1].lower()
    name = f'proy_{n}.{ext}'
    shutil.copy(path, f'{WORK}/word/media/{name}')
    rid = f'rIdP{n}'
    rels = rels.replace('</Relationships>', f'<Relationship Id="{rid}" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/image" Target="media/{name}"/></Relationships>')
    w, h = png_size(path)
    cx = int(width_cm * 360000)
    cy = int(cx * h / w)
    max_cy = int(19 * 360000)
    if cy > max_cy:
        cy = max_cy; cx = int(cy * w / h)
    drawing = (f'<w:r><w:drawing><wp:inline distT="0" distB="0" distL="0" distR="0"><wp:extent cx="{cx}" cy="{cy}"/>'
               f'<wp:docPr id="{n}" name="Imagen {n}"/><wp:cNvGraphicFramePr><a:graphicFrameLocks xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main" noChangeAspect="1"/></wp:cNvGraphicFramePr>'
               f'<a:graphic xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main"><a:graphicData uri="http://schemas.openxmlformats.org/drawingml/2006/picture">'
               f'<pic:pic xmlns:pic="http://schemas.openxmlformats.org/drawingml/2006/picture"><pic:nvPicPr><pic:cNvPr id="{n}" name="{name}"/><pic:cNvPicPr/></pic:nvPicPr>'
               f'<pic:blipFill><a:blip r:embed="{rid}"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill>'
               f'<pic:spPr><a:xfrm><a:off x="0" y="0"/><a:ext cx="{cx}" cy="{cy}"/></a:xfrm><a:prstGeom prst="rect"><a:avLst/></a:prstGeom></pic:spPr></pic:pic>'
               f'</a:graphicData></a:graphic></wp:inline></w:drawing></w:r>')
    out = f'<w:p><w:pPr><w:keepNext/><w:spacing w:after="60"/><w:jc w:val="center"/></w:pPr>{drawing}</w:p>'
    if caption:
        out += para(caption, size=18, align='center', italic=True, after=200)
    return out

def render(blocks):
    out = []
    for b in blocks:
        t = b['t']
        if t == 'p': out.append(para(b['text']))
        elif t == 'h3': out.append(h3(b['text']))
        elif t == 'ul': out.extend(bullet(i) for i in b['items'])
        elif t == 'table': out.append(table(b['header'], b['rows'], b['widths'], b.get('size', 19)))
        elif t == 'img': out.append(image(b['path'], b.get('width', 15.0), b.get('caption')))
        elif t == 'pagebreak': out.append('<w:p><w:r><w:br w:type="page"/></w:r></w:p>')
        else: raise ValueError(t)
    return ''.join(out)

# --------------------------------------------------------------------------- sección 2
start = x.find('2. DESARROLLO DE LA ACTIVIDAD PR', 46000)
end_text = x.find('3. Entregables', start)
end = x.rfind('<w:p ', 0, end_text)
region = x[start:end]
# Párrafos de encabezado Ttulo2 dentro de la región
heads = [m for m in re.finditer(r'<w:p [^>]*[^/]>(?:(?!</w:p>).)*?<w:pStyle w:val="Ttulo2"/>.*?</w:p>', region, re.S)]
first_p_end = region.find('</w:p>') + len('</w:p>')
new_region = region[:first_p_end]
for i, m in enumerate(heads):
    htxt = ''.join(re.findall(r'<w:t[^>]*>([^<]*)', m.group()))
    key = htxt.split(' ')[0]  # "2.1", "2.2", ...
    new_region += m.group() + render(cfg['secciones'][key])
x = x[:start] + new_region + x[end:]

# --------------------------------------------------------------------------- portada
names = cfg['autores']
def fill_names(xml):
    # "1." y "2." aparecen dos veces (cuadro de texto + alternativa VML)
    xml = re.sub(r'(<w:t[^>]*>)1\.(</w:t>)', lambda m: f'{m.group(1)}1. {escape(names[0])}{m.group(2)}', xml)
    xml = re.sub(r'(<w:t[^>]*>)2\. ?(</w:t>)', lambda m: f'{m.group(1)}2. {escape(names[1])}{m.group(2)}', xml)
    return xml
x = fill_names(x)

# Subtítulo rojo de la portada (ESP32-S3-WROOM1 (VS Code + ESP-IDF)) -> título del proyecto
def replace_para_text(xml, needle, new_text):
    count = 0
    pos = 0
    while True:
        i = xml.find(needle, pos)
        if i < 0: break
        s = xml.rfind('<w:p ', 0, i); e = xml.find('</w:p>', i) + 6
        p = xml[s:e]
        ts = list(re.finditer(r'(<w:t(?: [^>]*)?>)([^<]*)(</w:t>)', p))
        if ts:
            first = ts[0]
            p2 = p
            # vaciar todas menos la primera, de atrás hacia delante
            for t in reversed(ts[1:]):
                p2 = p2[:t.start(2)] + p2[t.end(2):]
            p2 = p2[:first.start(2)] + escape(new_text) + p2[first.end(2):]
            p2 = p2.replace(first.group(1), '<w:t xml:space="preserve">', 1) if 'xml:space' not in first.group(1) else p2
            xml = xml[:s] + p2 + xml[e:]
            pos = s + len(p2)
            count += 1
        else:
            pos = e
    return xml, count

# El texto está partido en varias runs; buscamos por "WROOM"
x, n = replace_para_text(x, 'WROOM', cfg['subtitulo_portada'])
assert n >= 1, 'subtítulo portada no encontrado'

# Índice: el guion original numera 2.6..2.9 pero las secciones son 2.5..2.8
for a, b in (('2.6 Pruebas y validación', '2.5 Pruebas y validación'), ('2.7 Métricas (opcional para bonus)', '2.6 Métricas (opcional para bonus)'),
             ('2.8 Resultados y discusión', '2.7 Resultados y discusión'), ('2.9 Trabajo futuro', '2.8 Trabajo futuro')):
    x = x.replace(f'>{a}<', f'>{b}<')

# --------------------------------------------------------------------------- entregables: enlaces
ent = x.find('3. Entregables', start + len(new_region) - 10)
ent_end = x.find('4. Presentación y defensa', ent)
ent_end = x.rfind('<w:p ', 0, ent_end)
x = x[:ent_end] + render(cfg['entregables_extra']) + x[ent_end:]

open(doc_p, 'w', encoding='utf-8').write(x)
open(rels_p, 'w', encoding='utf-8').write(rels)
open(ct_p, 'w', encoding='utf-8').write(ct)
if os.path.exists(OUT): os.remove(OUT)
os.system(f'cd {WORK} && zip -qXrD ../{OUT} .')
print('ok', OUT)
