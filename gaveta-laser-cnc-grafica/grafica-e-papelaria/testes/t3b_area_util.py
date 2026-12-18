# T3b — quantas tags cabem se a zona proibida for só o canto de cada marca (como a Silhouette documenta),
# e não uma faixa inteira em cima e embaixo. Código nosso.
import math, json
from shapely.geometry import box, Point
from shapely.ops import unary_union
O = (15.0, 20.0); W, H = 180.0, 250.0; L = 20.0; ZONA = 20.0
SANGRIA = 2.0; FOLGA = 2 * SANGRIA + 1.0
util = box(O[0], O[1], O[0] + W, O[1] + H)
cantos = [box(O[0], O[1], O[0] + L + ZONA / 2, O[1] + L + ZONA / 2),                 # quadrado + L de cima/esq.
          box(O[0] + W - L - ZONA / 2, O[1], O[0] + W, O[1] + L + ZONA / 2),          # L de cima/dir.
          box(O[0], O[1] + H - L - ZONA / 2, O[0] + L + ZONA / 2, O[1] + H)]          # L de baixo/esq.
livre = util.difference(unary_union(cantos))
def cabe(cx, cy, d): return livre.contains(Point(cx, cy).buffer(d / 2 + SANGRIA, 64))
def conta(d, hexa):
    passo = d + FOLGA; best = 0
    for ox in [i * passo / 6 for i in range(6)]:                 # testa deslocamentos
        for oy in [i * passo / 6 for i in range(6)]:
            n = 0; lin = 0; y = O[1] + d / 2 + SANGRIA + oy
            while y < O[1] + H:
                x = O[0] + d / 2 + SANGRIA + ox + ((passo / 2) if (hexa and lin % 2) else 0)
                while x < O[0] + W:
                    if cabe(x, y, d): n += 1
                    x += passo
                y += passo * (math.sqrt(3) / 2 if hexa else 1); lin += 1
            best = max(best, n)
    return best
r = {}
for d in (30, 45, 60):
    r[d] = {"grade": conta(d, False), "colmeia": conta(d, True)}
print(json.dumps(r))
