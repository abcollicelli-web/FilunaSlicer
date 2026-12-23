"""Filuna — módulo Blender (beta). Roda DENTRO do Blender, em segundo plano:

    blender -b --factory-startup -noaudio --python filuna_blender.py -- pedido.json saida.stl

Só faz os comandos fixos abaixo, lidos de um JSON. Não abre rede, não roda código vindo de fora, não lê nem grava fora
dos dois caminhos recebidos. O Filuna Slicer confere o sha256 deste arquivo antes de rodar (FilunaBlender.cpp).

Pedido: {"comandos": [ {"op": "cubo", "nome": "base", "tam": [40, 30, 10]}, ... ]}   (medidas em mm)

Comandos:
  cubo      nome, tam [x,y,z]
  cilindro  nome, raio, altura, lados (padrão 64)
  esfera    nome, raio, detalhe (padrão 4)
  cone      nome, raio, raio_topo (0), altura, lados (64)
  toro      nome, raio, espessura
  texto     nome, texto, tamanho, profundidade
  texto_na_face  nome (a peça que recebe), texto, face topo|base|frente|tras|esquerda|direita, tamanho, profundidade,
                 modo relevo|gravado (padrão relevo), desloca [u, v] no plano da face, giro (graus no plano)
  mover     nome, xyz [x,y,z]          (desloca a peça; o fatiador põe tudo na mesa ao abrir)
  girar     nome, graus [x,y,z]
  escalar   nome, xyz [fx,fy,fz]
  booleana  nome (recebe o resultado), com (a outra peça, some), operacao unir|subtrair|intersecao
  chanfro   nome, largura, segmentos (1 = chanfro reto, 3+ = arredondado)
  suavizar  nome, niveis (1 a 3)
  matriz    nome, quantidade, passo [x,y,z]
  casca     nome, espessura (deixa oca, parede para dentro)
  apagar    nome
"""
import json
import math
import sys

LIMITE_COMANDOS = 200
LIMITE_MM = 2000.0
LIMITE_FACES = 4_000_000   # faces de uma peça depois de suavizar ou repetir
OPS = {"cubo", "cilindro", "esfera", "cone", "toro", "texto", "mover", "girar", "escalar", "booleana", "chanfro",
       "suavizar", "matriz", "casca", "apagar", "texto_na_face"}
FACES = ("topo", "base", "frente", "tras", "esquerda", "direita")


class Recusa(Exception):
    pass


def _num(c, k, padrao=None, minimo=-LIMITE_MM, maximo=LIMITE_MM):
    v = c.get(k, padrao)
    if not isinstance(v, (int, float)) or isinstance(v, bool) or not (minimo <= float(v) <= maximo):
        raise Recusa(f"{c.get('op')}: '{k}' precisa ser um número de {minimo:g} a {maximo:g}")
    return float(v)


def _vet(c, k, padrao=None, minimo=-LIMITE_MM, maximo=LIMITE_MM):
    v = c.get(k, padrao)
    if not isinstance(v, list) or len(v) != 3 or not all(isinstance(x, (int, float)) and not isinstance(x, bool) for x in v):
        raise Recusa(f"{c.get('op')}: '{k}' precisa ser [x, y, z]")
    if not all(minimo <= float(x) <= maximo for x in v):
        raise Recusa(f"{c.get('op')}: '{k}' fora do limite ({minimo:g} a {maximo:g})")
    return [float(x) for x in v]


def _nome(c, k="nome"):
    v = c.get(k)
    if not isinstance(v, str) or not v.strip() or len(v) > 40:
        raise Recusa(f"{c.get('op')}: '{k}' precisa de um nome curto")
    return v.strip()


def validar(pedido):
    """Confere o pedido inteiro antes de mexer no Blender (pode rodar fora dele, nos testes)."""
    if not isinstance(pedido, dict) or not isinstance(pedido.get("comandos"), list):
        raise Recusa("O pedido precisa de uma lista 'comandos'")
    cmds = pedido["comandos"]
    if not cmds or len(cmds) > LIMITE_COMANDOS:
        raise Recusa(f"De 1 a {LIMITE_COMANDOS} comandos")
    existentes = set()
    for c in cmds:
        if not isinstance(c, dict) or c.get("op") not in OPS:
            raise Recusa(f"Comando desconhecido: {c.get('op') if isinstance(c, dict) else c!r}")
        op, nome = c["op"], _nome(c)
        if op in ("cubo", "cilindro", "esfera", "cone", "toro", "texto"):
            if op == "cubo":
                _vet(c, "tam", minimo=0.1)
            elif op == "cilindro":
                _num(c, "raio", minimo=0.05); _num(c, "altura", minimo=0.05); _num(c, "lados", 64, 3, 512)
            elif op == "esfera":
                _num(c, "raio", minimo=0.05); _num(c, "detalhe", 4, 1, 7)
            elif op == "cone":
                _num(c, "raio", minimo=0.0); _num(c, "raio_topo", 0.0, 0.0); _num(c, "altura", minimo=0.05); _num(c, "lados", 64, 3, 512)
            elif op == "toro":
                _num(c, "raio", minimo=0.1); _num(c, "espessura", minimo=0.05)
            else:
                t = c.get("texto")
                if not isinstance(t, str) or not t.strip() or len(t) > 120:
                    raise Recusa("texto: de 1 a 120 letras")
                _num(c, "tamanho", 10, 1, 500); _num(c, "profundidade", 2, 0.2, 200)
            existentes.add(nome)
            continue
        if nome not in existentes:
            raise Recusa(f"{op}: a peça '{nome}' não existe (crie antes)")
        if op == "mover":
            _vet(c, "xyz")
        elif op == "girar":
            _vet(c, "graus", minimo=-3600, maximo=3600)
        elif op == "escalar":
            _vet(c, "xyz", minimo=0.01, maximo=100)
        elif op == "booleana":
            com = _nome(c, "com")
            if com not in existentes or com == nome:
                raise Recusa("booleana: 'com' precisa ser outra peça que já existe")
            if c.get("operacao") not in ("unir", "subtrair", "intersecao"):
                raise Recusa("booleana: operacao unir, subtrair ou intersecao")
            existentes.discard(com)
        elif op == "chanfro":
            _num(c, "largura", minimo=0.05, maximo=100); _num(c, "segmentos", 1, 1, 12)
        elif op == "suavizar":
            _num(c, "niveis", 1, 1, 3)
        elif op == "matriz":
            _num(c, "quantidade", minimo=2, maximo=100); _vet(c, "passo")
        elif op == "casca":
            _num(c, "espessura", minimo=0.2, maximo=50)
        elif op == "apagar":
            existentes.discard(nome)
        elif op == "texto_na_face":
            t = c.get("texto")
            if not isinstance(t, str) or not t.strip() or len(t) > 120:
                raise Recusa("texto_na_face: de 1 a 120 letras")
            if c.get("face", "topo") not in FACES:
                raise Recusa("texto_na_face: face topo, base, frente, tras, esquerda ou direita")
            if c.get("modo", "relevo") not in ("relevo", "gravado"):
                raise Recusa("texto_na_face: modo relevo ou gravado")
            _num(c, "tamanho", 10, 1, 500); _num(c, "profundidade", 1, 0.2, 50); _num(c, "giro", 0, -360, 360)
            d = c.get("desloca", [0, 0])
            if not isinstance(d, list) or len(d) != 2 or not all(isinstance(x, (int, float)) and not isinstance(x, bool) and abs(x) <= LIMITE_MM for x in d):
                raise Recusa("texto_na_face: 'desloca' precisa ser [u, v] em mm")
    if not existentes:
        raise Recusa("No fim não sobrou nenhuma peça para exportar")
    return cmds


def executar(cmds, saida):
    import bpy  # só existe dentro do Blender

    bpy.ops.wm.read_factory_settings(use_empty=True)
    cena = bpy.context.scene
    cena.unit_settings.system = "METRIC"
    cena.unit_settings.scale_length = 0.001   # 1 unidade = 1 mm
    pecas = {}

    def ativo(obj):
        bpy.ops.object.select_all(action="DESELECT")
        obj.select_set(True)
        bpy.context.view_layer.objects.active = obj

    def aplicar(obj, mod):
        ativo(obj)
        bpy.ops.object.modifier_apply(modifier=mod.name)

    def apoiar(obj):
        """Base da peça na mesa (z = 0), como o fatiador espera."""
        bpy.context.view_layer.update()
        zs = [(obj.matrix_world @ v.co).z for v in obj.data.vertices]
        if zs:
            obj.location.z -= min(zs)

    def texto_na_face(alvo, c):
        """Texto em relevo ou gravado no centro de uma face da caixa que envolve a peça (mais desloca [u, v])."""
        from mathutils import Matrix, Vector
        bpy.context.view_layer.update()
        pts = [alvo.matrix_world @ v.co for v in alvo.data.vertices]
        if not pts:
            raise Recusa("texto_na_face: a peça ficou vazia depois dos passos anteriores")
        lo = Vector((min(p.x for p in pts), min(p.y for p in pts), min(p.z for p in pts)))
        hi = Vector((max(p.x for p in pts), max(p.y for p in pts), max(p.z for p in pts)))
        meio = (lo + hi) / 2
        face = c.get("face", "topo")
        # giro que leva a normal do texto (+Z) para a face, de modo que ele fique de pé e legível de fora
        rx = lambda g: Matrix.Rotation(math.radians(g), 4, "X")  # noqa: E731
        rz = lambda g: Matrix.Rotation(math.radians(g), 4, "Z")  # noqa: E731
        base_rot = {"topo": Matrix.Identity(4), "base": rx(180), "frente": rx(90), "tras": rz(180) @ rx(90),
                    "direita": rz(90) @ rx(90), "esquerda": rz(-90) @ rx(90)}[face]
        normal = {"topo": Vector((0, 0, 1)), "base": Vector((0, 0, -1)), "frente": Vector((0, -1, 0)), "tras": Vector((0, 1, 0)),
                  "direita": Vector((1, 0, 0)), "esquerda": Vector((-1, 0, 0))}[face]
        centro = Vector((meio.x, meio.y, meio.z))
        if normal.x: centro.x = hi.x if normal.x > 0 else lo.x
        if normal.y: centro.y = hi.y if normal.y > 0 else lo.y
        if normal.z: centro.z = hi.z if normal.z > 0 else lo.z
        prof, folga = float(c.get("profundidade", 1)), 0.05
        gravado = c.get("modo", "relevo") == "gravado"
        bpy.ops.object.text_add(location=(0, 0, 0))
        t = bpy.context.active_object
        t.data.body = c["texto"]
        t.data.size = float(c.get("tamanho", 10))
        t.data.extrude = (prof + folga) / 2          # espessura total prof + folga, centrada em z = 0
        t.data.align_x = "CENTER"
        t.data.align_y = "CENTER"
        ativo(t)
        bpy.ops.object.convert(target="MESH")
        t = bpy.context.active_object
        u, v = c.get("desloca", [0, 0])
        # no plano do texto: desloca e gira; depois deita na face e leva até ela
        sinal = -1 if gravado else 1
        local = Matrix.Translation((u, v, sinal * (prof - folga) / 2)) @ rz(float(c.get("giro", 0)))
        t.matrix_world = Matrix.Translation(centro) @ base_rot @ local
        ativo(t)
        bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
        m = alvo.modifiers.new("filuna_texto", "BOOLEAN")
        m.operation = "DIFFERENCE" if gravado else "UNION"
        m.object = t
        m.solver = "EXACT"
        aplicar(alvo, m)
        bpy.data.objects.remove(t, do_unlink=True)

    def cabe(obj, vezes):
        """Suavizar e repetir multiplicam as faces: para antes de travar o computador."""
        if len(obj.data.polygons) * vezes > LIMITE_FACES:
            raise Recusa("A peça ficaria com faces demais. Use menos repetições ou menos suavização.")

    for c in cmds:
        op, nome = c["op"], c["nome"].strip()
        if op in ("cubo", "cilindro", "esfera", "cone", "toro", "texto") and nome in pecas:
            bpy.data.objects.remove(pecas.pop(nome), do_unlink=True)   # recriada com o mesmo nome: sai a antiga
        if op == "cubo":
            x, y, z = c["tam"]
            bpy.ops.mesh.primitive_cube_add(size=1, location=(0, 0, z / 2))
            o = bpy.context.active_object
            o.scale = (x, y, z)
            bpy.ops.object.transform_apply(scale=True)
        elif op == "cilindro":
            bpy.ops.mesh.primitive_cylinder_add(vertices=int(c.get("lados", 64)), radius=c["raio"], depth=c["altura"],
                                                location=(0, 0, c["altura"] / 2))
            o = bpy.context.active_object
        elif op == "esfera":
            bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=int(c.get("detalhe", 4)), radius=c["raio"], location=(0, 0, c["raio"]))
            o = bpy.context.active_object
        elif op == "cone":
            bpy.ops.mesh.primitive_cone_add(vertices=int(c.get("lados", 64)), radius1=c["raio"], radius2=c.get("raio_topo", 0.0),
                                            depth=c["altura"], location=(0, 0, c["altura"] / 2))
            o = bpy.context.active_object
        elif op == "toro":
            bpy.ops.mesh.primitive_torus_add(major_radius=c["raio"], minor_radius=c["espessura"] / 2,
                                             location=(0, 0, c["espessura"] / 2))
            o = bpy.context.active_object
        elif op == "texto":
            bpy.ops.object.text_add(location=(0, 0, 0))
            o = bpy.context.active_object
            o.data.body = c["texto"]
            o.data.size = c.get("tamanho", 10)
            o.data.extrude = c.get("profundidade", 2) / 2
            o.data.align_x = "CENTER"
            o.data.align_y = "CENTER"
            ativo(o)
            bpy.ops.object.convert(target="MESH")
            o = bpy.context.active_object
            apoiar(o)
        else:
            o = pecas[nome]
        if op in ("cubo", "cilindro", "esfera", "cone", "toro", "texto"):
            o.name = nome
            pecas[nome] = o
        elif op == "mover":
            x, y, z = c["xyz"]
            o.location = (o.location.x + x, o.location.y + y, o.location.z + z)
        elif op == "girar":
            o.rotation_euler = tuple(math.radians(g) for g in c["graus"])
            ativo(o)
            bpy.ops.object.transform_apply(rotation=True)
        elif op == "escalar":
            o.scale = tuple(c["xyz"])
            ativo(o)
            bpy.ops.object.transform_apply(scale=True)
        elif op == "booleana":
            outra = pecas.pop(c["com"].strip())
            m = o.modifiers.new("filuna_bool", "BOOLEAN")
            m.operation = {"unir": "UNION", "subtrair": "DIFFERENCE", "intersecao": "INTERSECT"}[c["operacao"]]
            m.object = outra
            m.solver = "EXACT"
            aplicar(o, m)
            bpy.data.objects.remove(outra, do_unlink=True)
        elif op == "chanfro":
            m = o.modifiers.new("filuna_chanfro", "BEVEL")
            m.width = c["largura"]
            m.segments = int(c.get("segmentos", 1))
            m.limit_method = "ANGLE"
            aplicar(o, m)
        elif op == "suavizar":
            cabe(o, 6 * 4 ** (int(c.get("niveis", 1)) - 1))
            m = o.modifiers.new("filuna_suave", "SUBSURF")
            m.levels = m.render_levels = int(c.get("niveis", 1))
            aplicar(o, m)
        elif op == "matriz":
            cabe(o, int(c["quantidade"]))
            m = o.modifiers.new("filuna_matriz", "ARRAY")
            m.count = int(c["quantidade"])
            m.use_relative_offset = False
            m.use_constant_offset = True
            m.constant_offset_displace = tuple(c["passo"])
            aplicar(o, m)
        elif op == "casca":
            m = o.modifiers.new("filuna_casca", "SOLIDIFY")
            m.thickness = c["espessura"]
            m.offset = -1.0
            aplicar(o, m)
        elif op == "apagar":
            bpy.data.objects.remove(pecas.pop(nome), do_unlink=True)
        elif op == "texto_na_face":
            texto_na_face(o, c)

    bpy.ops.object.select_all(action="DESELECT")
    for o in pecas.values():
        o.select_set(True)
    # STL em mm (a cena está em mm; global_scale 1 mantém os números)
    if "stl_export" in dir(bpy.ops.wm):   # hasattr diz sim para qualquer nome no bpy.ops
        bpy.ops.wm.stl_export(filepath=saida, export_selected_objects=True, global_scale=1.0, apply_modifiers=True)
    else:
        bpy.ops.export_mesh.stl(filepath=saida, use_selection=True, global_scale=1.0)
    return sorted(pecas)


def _resultado(saida, r):
    """O resultado vai num arquivo ao lado da saída (<saida>.json): o Filuna lê dele, não da tela do Blender."""
    texto = json.dumps(r, ensure_ascii=False)
    if saida:
        with open(saida + ".json", "w", encoding="utf-8") as f:
            f.write(texto)
    print("FILUNA_RESULTADO " + json.dumps(r))   # só ASCII: a tela do Windows pode não aceitar acento


def main(argv):
    args = argv[argv.index("--") + 1:] if "--" in argv else []
    if len(args) != 2:
        print(json.dumps({"ok": False, "erro": "uso: -- pedido.json saida.stl"}))
        return 2
    try:
        with open(args[0], encoding="utf-8") as f:
            cmds = validar(json.load(f))
        nomes = executar(cmds, args[1])
        _resultado(args[1], {"ok": True, "pecas": nomes})
        return 0
    except Recusa as e:
        _resultado(args[1], {"ok": False, "erro": str(e)})
        return 3
    except Exception as e:  # erro do Blender: volta em texto, sem derrubar o programa
        _resultado(args[1], {"ok": False, "erro": f"O Blender não conseguiu: {e}"})
        return 4


if __name__ == "__main__":
    sys.exit(main(sys.argv))
