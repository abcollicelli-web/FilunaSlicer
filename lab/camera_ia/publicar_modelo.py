#!/usr/bin/env python3
"""Publica a cabeça da IA da câmera (Filuna Slicer 2.5.107, item 7), assinada pela Filuna.

O Slicer baixa de https://filuna3d.com/api/slicer/v1/camera-ia/modelo, confere a assinatura Ed25519 com a chave
pública fixa no programa (a mesma das correções de perfis) e só usa se o tipo estiver certo, as medidas baterem com
o modelo base que veio no programa e a versão for maior que a que ele já tem. É dado: nenhum código muda.

  sudo python3 publicar_modelo.py --arquivo cabeca.json --canal beta

A cabeça sai do treinar.py (que diz a licença de cada conjunto de dados dentro dela). Canal "beta": só a conta de
administrador recebe. Canal "todos": todos os clientes com a chave camera_ia ligada.
Recusa (saída 4): JSON inválido, tipo errado, medidas erradas, dado sem licença ou versão que não sobe.
Outra publicação em andamento: saída 3. Registro em <destino>/camera-ia/publicacoes.log.
"""
from __future__ import annotations

import argparse
import base64
import fcntl
import json
import re
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

CANAIS = ("beta", "todos")


def recusar(msg: str) -> None:
    print(f"RECUSADO: {msg}", file=sys.stderr)
    raise SystemExit(4)


def versao_tupla(v: str) -> tuple[int, ...]:
    if not re.fullmatch(r"\d{1,4}(\.\d{1,4}){2}", v or ""):
        recusar(f"versão inválida: {v!r}")
    return tuple(int(x) for x in v.split("."))


def conferir(doc: dict) -> None:
    if not isinstance(doc, dict) or doc.get("tipo") != "camera_ia_modelo":
        recusar("não é uma cabeça da IA da câmera (tipo camera_ia_modelo)")
    versao_tupla(doc.get("versao", ""))
    cls, n = doc.get("classes"), doc.get("dimensao")
    if not isinstance(cls, list) or len(cls) < 2 or cls[0] != "ok" or not isinstance(n, int) or n <= 0:
        recusar("classes ou dimensão inválidas")
    if len(doc.get("pesos", [])) != len(cls) or len(doc.get("vies", [])) != len(cls):
        recusar("pesos/viés não batem com as classes")
    if any(len(l) != n for l in doc["pesos"]) or len(doc.get("media", [])) != n or len(doc.get("desvio", [])) != n:
        recusar("medidas não batem com a dimensão")
    dados = doc.get("dados") or []
    if not dados or any(not d.get("licenca") for d in dados):
        recusar("cada conjunto de dados precisa dizer a licença")
    if any(re.search(r"\bNC\b|NonCommercial|não comercial", d["licenca"], re.I) for d in dados):
        recusar("licença sem uso comercial não pode entrar")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--arquivo", type=Path, required=True, help="cabeça gerada pelo treinar.py")
    ap.add_argument("--canal", choices=CANAIS, default="beta")
    ap.add_argument("--destino", type=Path, default=Path("/var/lib/filuna-v2/modulos"))
    ap.add_argument("--chave", type=Path, default=Path("/root/.filuna-modulos/ed25519.pem"))
    ns = ap.parse_args()

    raiz = ns.destino / "camera-ia"
    raiz.mkdir(parents=True, exist_ok=True)
    trava = open(raiz / ".publicar.lock", "w")
    try:
        fcntl.flock(trava, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        print("RECUSADO: outra publicação está em andamento", file=sys.stderr)
        return 3
    try:
        doc = json.loads(ns.arquivo.read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        recusar(f"{ns.arquivo} não é JSON válido: {e}")
    conferir(doc)
    nova = versao_tupla(doc["versao"])
    atual = raiz / f"{ns.canal}.json"
    if atual.is_file():
        antiga = json.loads(atual.read_text(encoding="utf-8")).get("versao", "0.0.0")
        if nova <= versao_tupla(antiga):
            recusar(f"versão {doc['versao']} não é maior que a publicada no canal {ns.canal} ({antiga})")
    doc["gerado_em"] = datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    texto = json.dumps(doc, ensure_ascii=False, sort_keys=True)
    temp = raiz / ".documento.json"
    temp.write_text(texto, encoding="utf-8")
    assinatura = subprocess.run(["openssl", "pkeyutl", "-sign", "-inkey", str(ns.chave), "-rawin", "-in", str(temp)],
                                capture_output=True)
    temp.unlink()
    if assinatura.returncode != 0 or len(assinatura.stdout) != 64:
        print("ERRO: não consegui assinar (confira a chave)", file=sys.stderr)
        return 1
    # o .sig primeiro: o site só entrega quando os dois existem, e o documento novo nunca fica com a assinatura velha
    (raiz / f"{ns.canal}.json.sig.novo").write_text(base64.b64encode(assinatura.stdout).decode() + "\n", encoding="ascii")
    (raiz / f"{ns.canal}.json.novo").write_text(texto, encoding="utf-8")
    (raiz / f"{ns.canal}.json.sig.novo").replace(raiz / f"{ns.canal}.json.sig")
    (raiz / f"{ns.canal}.json.novo").replace(raiz / f"{ns.canal}.json")
    with open(raiz / "publicacoes.log", "a", encoding="utf-8") as log:
        log.write(json.dumps({"em": doc["gerado_em"], "versao": doc["versao"], "canal": ns.canal, "classes": doc["classes"],
                              "dados": doc["dados"]}, ensure_ascii=False) + "\n")
    print(f"Publicado: IA da câmera {doc['versao']} ({', '.join(doc['classes'])}) no canal {ns.canal}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
