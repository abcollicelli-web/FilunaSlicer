# T2 — o kit da festa (60 tags, 20 caixinhas planificadas, 1 topo) encaixado:
# (a) caixa-retângulo em prateleiras (o que programas simples fazem) x (b) sparrow (MIT, estado da arte).
# Todas as peças já com 2,5 mm de folga em volta (sangria 2 mm + meio milímetro).
import json, math
from shapely.geometry import Polygon, Point
from shapely import affinity
F = 2.5
H = 250.0                                       # altura útil de uma A4 entre marcas (mm)
def circ(d): return Point(0, 0).buffer(d / 2 + F, 24)
def caixinha():                                 # planificação em cruz de uma caixinha milk 5x5x7 (mm)
    a, b, c = 50, 50, 70
    p = Polygon([(0, 25), (a, 25), (a, 0), (2*a, 0), (2*a, 25), (2*a + b, 25), (2*a + b + 10, 30), (2*a + b + 10, 25 + c - 5),
                 (2*a + b, 25 + c), (2*a, 25 + c), (2*a, 25 + c + 45), (a, 25 + c + 45), (a, 25 + c), (0, 25 + c)])
    return p.buffer(F, join_style=2)
def topo():                                     # silhueta do dino do topo de bolo
    p = Polygon([(0, 140), (10, 80), (45, 45), (95, 35), (120, 0), (140, 10), (132, 45), (165, 70), (180, 140)])
    return p.buffer(F, join_style=2)
pecas = [("tag", circ(45), 60), ("caixinha", caixinha(), 20), ("topo", topo(), 1)]
area_itens = sum(p.area * n for _, p, n in pecas)
# (a) prateleiras com a caixa de cada peça, na faixa de 250 mm de altura, peças maiores primeiro
caixas = []
for nome, p, n in pecas:
    x0, y0, x1, y1 = p.bounds; caixas += [(x1 - x0, y1 - y0)] * n
caixas.sort(key=lambda c: -c[1])
largura, colunas = 0.0, []                      # empilha em colunas de 250 mm (prateleiras verticais)
col_w = col_h = 0.0
for w, h in caixas:
    if col_h + h > H: largura += col_w; col_w = col_h = 0.0
    col_h += h; col_w = max(col_w, w)
largura += col_w
inst = {"name": "kit_festa", "strip_height": H, "items": []}
for i, (nome, p, n) in enumerate(pecas):
    q = affinity.translate(p, -p.bounds[0], -p.bounds[1])
    pts = [list(map(lambda v: round(v, 3), c)) for c in list(q.exterior.coords)[:-1]]
    inst["items"].append({"id": i, "demand": n, "orientation": {"rotation": {"mode": "discrete", "angles": [0, 90, 180, 270]}},
                          "shape": {"type": "simple_polygon", "data": pts}})
json.dump(inst, open("/estudo/saida/t2-kit.json", "w"))
print(json.dumps({"area_itens_mm2": round(area_itens), "prateleiras_largura_mm": round(largura, 1),
                  "prateleiras_aproveitamento": round(area_itens / (largura * H), 3),
                  "prateleiras_folhas_A4": math.ceil(largura / 180.0)}))
