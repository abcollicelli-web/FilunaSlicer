# T2b — o mesmo kit, agora em FOLHAS A4 de verdade (bin packing), com a zona das marcas proibida (qualidade 0).
import json
k = json.load(open("/estudo/saida/t2-kit.json"))
W, H = 180.0, 250.0; L = 30.0                      # área entre marcas; canto proibido 30 x 30 mm (L + zona)
canto = lambda x0, y0: {"quality": 0, "shape": {"type": "simple_polygon", "data": [[x0, y0], [x0 + L, y0], [x0 + L, y0 + L], [x0, y0 + L]]}}
folha = {"id": 0, "cost": 1, "stock": 40,
         "shape": {"type": "simple_polygon", "data": [[0, 0], [W, 0], [W, H], [0, H]]},
         "zones": [canto(0, H - L), canto(W - L, H - L), canto(0, 0)]}
inst = {"name": "kit_festa_a4", "items": k["items"], "bins": [folha]}
json.dump(inst, open("/estudo/saida/t2b-kit-a4.json", "w"))
print("ok")
