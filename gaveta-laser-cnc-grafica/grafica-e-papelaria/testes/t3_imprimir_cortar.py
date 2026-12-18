# T3 — protótipo PRÓPRIO do Filuna (escrito do zero, sem código de terceiros):
# uma folha A4 com tags redondas, sangria, marcas de registro no padrão Cameo/Portrait
# (quadrado 5 mm + cantos em L de 20 mm, traço 0,3 mm) e o arquivo de corte GPGL gerado da MESMA geometria.
# Depois rasteriza o PDF com o Ghostscript e mede se a linha de corte cai na borda impressa.
import math, json, subprocess, sys
import cairo

MM = 72 / 25.4                     # pontos PDF por mm
A4 = (210.0, 297.0)
REG_O = (15.0, 20.0)               # origem das marcas (x, y) em mm
REG_W, REG_H = 180.0, 250.0        # distância entre marcas
SQ, L, TRACO = 5.0, 20.0, 0.3      # quadrado, perna do L, espessura
SANGRIA = 2.0
TAG_D = float(sys.argv[1]) if len(sys.argv) > 1 else 45.0
FOLGA = 2 * 2.0 + 1.0                # entre cortes: 2 sangrias + 1 mm, senão a arte de uma tag invade a outra

# zona útil: dentro das marcas, longe 20 mm das pernas dos L (zona sem impressão)
ux0, uy0 = REG_O[0] + L * 0 + SQ + 1, REG_O[1] + SQ + 1
area = dict(x0=REG_O[0] + 1.0, y0=REG_O[1] + L + 1.0, x1=REG_O[0] + REG_W - 1.0, y1=REG_O[1] + REG_H - L - 1.0)

def grade(d):
    passo = d + FOLGA
    pts = []
    y = area['y0'] + d / 2
    while y + d / 2 <= area['y1']:
        x = area['x0'] + d / 2
        while x + d / 2 <= area['x1']:
            pts.append((x, y)); x += passo
        y += passo
    return pts

def colmeia(d):
    passo = d + FOLGA
    dy = passo * math.sqrt(3) / 2
    pts, lin = [], 0
    y = area['y0'] + d / 2
    while y + d / 2 <= area['y1']:
        x = area['x0'] + d / 2 + (passo / 2 if lin % 2 else 0)
        while x + d / 2 <= area['x1']:
            pts.append((x, y)); x += passo
        y += dy; lin += 1
    return pts

g, c = grade(TAG_D), colmeia(TAG_D)
pts = c if len(c) >= len(g) else g
print(json.dumps({"tag_mm": TAG_D, "por_folha_grade": len(g), "por_folha_colmeia": len(c), "usado": "colmeia" if pts is c else "grade"}))

# ---------- PDF ----------
surf = cairo.PDFSurface('/estudo/saida/t3-folha.pdf', A4[0] * MM, A4[1] * MM)
cr = cairo.Context(surf); cr.scale(MM, MM)
cr.set_source_rgb(1, 1, 1); cr.paint()
for (x, y) in pts:                                   # arte com sangria
    cr.arc(x, y, TAG_D / 2 + SANGRIA, 0, 2 * math.pi); cr.set_source_rgb(0.949, 0.663, 0.231); cr.fill()
    cr.arc(x, y, TAG_D / 2 * 0.74, 0, 2 * math.pi); cr.set_source_rgb(1, 0.973, 0.925); cr.fill()
cr.set_source_rgb(0, 0, 0)                           # marcas
cr.rectangle(REG_O[0], REG_O[1], SQ, SQ); cr.fill()
cr.set_line_width(TRACO); cr.set_line_cap(cairo.LINE_CAP_SQUARE)
tr = (REG_O[0] + REG_W, REG_O[1]); bl = (REG_O[0], REG_O[1] + REG_H)
for (cx, cy, hx, vy) in [(tr[0], tr[1], -1, 1), (bl[0], bl[1], 1, -1)]:
    cr.move_to(cx + hx * L, cy); cr.line_to(cx, cy); cr.line_to(cx, cy + vy * L); cr.stroke()
surf.finish()

# ---------- GPGL (comandos documentados publicamente; implementação nossa) ----------
SU = 20.0
def su(v): return int(round(v * SU))
cmds = ["TB99", "TB52,2", "TB51,%d" % su(L), "TB53,%d" % max(1, su(TRACO * 1.65)), "TB55,1",
        "TB123,%d,%d,%d,%d" % (su(REG_H), su(REG_W), su(max(REG_O[1] - 10, 0)), su(max(REG_O[0] - 10, 0)))]
cortes = []
for (x, y) in pts:
    n = max(36, int(math.pi * TAG_D / 0.5))          # segmento <= 0,5 mm
    poly = [(x + TAG_D / 2 * math.cos(2 * math.pi * k / n), y + TAG_D / 2 * math.sin(2 * math.pi * k / n)) for k in range(n + 1)]
    cortes.append(poly)
    rel = [(px - REG_O[0], py - REG_O[1]) for (px, py) in poly]      # origem lógica = marca
    cmds.append("M%d,%d" % (su(rel[0][1]), su(rel[0][0])))           # GPGL: y,x
    cmds += ["D%d,%d" % (su(py), su(px)) for (px, py) in rel[1:]]
open('/estudo/saida/t3-corte.gpgl', 'w').write("\x03".join(cmds) + "\x03")
json.dump({"reg_o": REG_O, "cortes": cortes[:3], "centros": pts}, open('/estudo/saida/t3-geo.json', 'w'))

# ---------- conferência: rasteriza a 600 dpi e mede ----------
DPI = 600; PX = DPI / 25.4
subprocess.run(["gs", "-q", "-dNOPAUSE", "-dBATCH", "-sDEVICE=png16m", "-r%d" % DPI, "-o", "/estudo/saida/t3-600.png", "/estudo/saida/t3-folha.pdf"], check=True)
from PIL import Image
im = Image.open('/estudo/saida/t3-600.png').convert('RGB'); W, H = im.size
px = im.load()
def escuro(p): return sum(p) < 150
# 1) quadrado preto: canto de cima à esquerda medido
xs = [x for x in range(int((REG_O[0] - 3) * PX), int((REG_O[0] + 8) * PX)) if escuro(px[x, int((REG_O[1] + 2.5) * PX)])]
ys = [y for y in range(int((REG_O[1] - 3) * PX), int((REG_O[1] + 8) * PX)) if escuro(px[int((REG_O[0] + 2.5) * PX), y])]
quad_x, quad_y = xs[0] / PX, ys[0] / PX
# 2) para cada tag, a borda impressa da sangria no eixo x à direita deve estar 2 mm FORA do corte
erros = []
for (cx, cy) in pts:
    yy = int(cy * PX); x = int((cx + TAG_D / 2 * 0.9) * PX)
    while x < W - 1 and min(px[x, yy]) < 250: x += 1
    borda = x / PX
    erros.append(abs((borda - (cx + TAG_D / 2)) - SANGRIA))
r = {"pagina_px": [W, H], "quadrado_medido_mm": [round(quad_x, 3), round(quad_y, 3)], "quadrado_esperado_mm": list(REG_O),
     "erro_quadrado_mm": round(max(abs(quad_x - REG_O[0]), abs(quad_y - REG_O[1])), 3),
     "tags": len(pts), "erro_sangria_max_mm": round(max(erros), 3), "comandos_gpgl": len(cmds)}
print(json.dumps(r))
