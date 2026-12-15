import sys; import os; sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "resources", "filuna", "blender"))
import pytest, filuna_blender as fb

def ok(cmds): return fb.validar({"comandos": cmds})

def test_caixa_com_nome():
    ok([{"op": "cubo", "nome": "caixa", "tam": [60, 40, 30]},
        {"op": "casca", "nome": "caixa", "espessura": 2},
        {"op": "texto", "nome": "nome", "texto": "Ana", "tamanho": 12, "profundidade": 2},
        {"op": "girar", "nome": "nome", "graus": [90, 0, 0]},
        {"op": "mover", "nome": "nome", "xyz": [0, -20, 15]},
        {"op": "booleana", "nome": "caixa", "com": "nome", "operacao": "unir"},
        {"op": "chanfro", "nome": "caixa", "largura": 1, "segmentos": 3}])

@pytest.mark.parametrize("cmds,erro", [
    ([], "De 1"), ([{"op": "python", "nome": "x"}], "desconhecido"),
    ([{"op": "mover", "nome": "x", "xyz": [0, 0, 0]}], "não existe"),
    ([{"op": "cubo", "nome": "a", "tam": [1, 1, 99999]}], "fora do limite"),
    ([{"op": "cubo", "nome": "a", "tam": [1, 1, 1]}, {"op": "booleana", "nome": "a", "com": "a", "operacao": "unir"}], "outra peça"),
    ([{"op": "cubo", "nome": "a", "tam": [1, 1, 1]}, {"op": "apagar", "nome": "a"}], "nenhuma peça"),
    ([{"op": "cubo", "nome": "a", "tam": [1, 1, True]}], "[x, y, z]"),
])
def test_recusas(cmds, erro):
    with pytest.raises(fb.Recusa, match=erro.replace("[", r"\[").replace("]", r"\]")):
        ok(cmds)

def test_main_sem_args(capsys):
    assert fb.main(["blender"]) == 2


def test_sha_do_roteiro_confere_com_o_programa():
    """FilunaBlender.cpp só roda o roteiro com o sha256 combinado; editar o .py exige atualizar a constante."""
    import hashlib, re
    raiz = os.path.join(os.path.dirname(__file__), "..", "..")
    texto = open(os.path.join(raiz, "resources", "filuna", "blender", "filuna_blender.py"), "rb").read().replace(b"\r", b"")
    cpp = open(os.path.join(raiz, "src", "slic3r", "GUI", "FilunaBlender.cpp"), encoding="utf-8").read()
    assert re.search(r'SHA_ROTEIRO = "([0-9a-f]{64})"', cpp).group(1) == hashlib.sha256(texto).hexdigest()


def test_pares_de_treino_passam_no_validar(tmp_path):
    import subprocess
    saida = tmp_path / "p.jsonl"
    subprocess.run([sys.executable, os.path.join(os.path.dirname(__file__), "gerar_pares.py"), "--saida", str(saida), "--quantidade", "300"], check=True)
    import json
    linhas = [json.loads(l) for l in saida.read_text(encoding="utf-8").splitlines()]
    assert len(linhas) == 300 and all(fb.validar({"comandos": p["comandos"]}) for p in linhas)
