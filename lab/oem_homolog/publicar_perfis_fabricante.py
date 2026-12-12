#!/usr/bin/env python3
"""Publica o catálogo "Perfis dos fabricantes" (Filuna Slicer 2.5.107, item 5), assinado pela Filuna.

O Filuna Slicer consulta https://filuna3d.com/api/slicer/v1/perfis-fabricante, confere a assinatura Ed25519 do
documento com a chave pública fixa no programa (a mesma das correções de perfis, camada 1) e só usa o catálogo do
servidor se ele for do tipo certo e de versão maior que a cópia que veio no programa. Nada de código muda: é dado.

O catálogo sai de um commit do repositório do Filuna Slicer (resources/filuna/perfis-fabricante.json), então cada
número é revisado no git (com o link da fonte do fabricante) antes de ir ao ar.

  sudo python3 publicar_perfis_fabricante.py --repo /srv/filuna-homolog/repo --ref <commit> --canal beta

Canal "beta": só a conta de administrador recebe (para testar). Canal "todos": todos os clientes.
Recusa (saída 4): JSON inválido, tipo errado, item sem fonte oficial, número fora do lugar ou versão que não sobe.
Outra publicação em andamento: saída 3. Registro em <destino>/perfis-fabricante/publicacoes.log.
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
ARQUIVO = "resources/filuna/perfis-fabricante.json"
ORIGENS = ("fabricante", "faixa", "faixa_maximo", "generico")


def recusar(msg: str) -> None:
    print(f"RECUSADO: {msg}", file=sys.stderr)
    raise SystemExit(4)


def versao_tupla(v: str) -> tuple[int, ...]:
    if not re.fullmatch(r"\d{1,4}(\.\d{1,4}){2}", v or ""):
        recusar(f"versão '{v}' inválida (use 1.2.3)")
    return tuple(int(p) for p in v.split("."))


def _numero(v) -> bool:
    return isinstance(v, (int, float)) and not isinstance(v, bool)


def conferir(doc: dict) -> None:
    """O programa confia no que for assinado: aqui se garante que cada número está no lugar e tem fonte."""
    if doc.get("tipo") != "perfis_fabricante" or not isinstance(doc.get("itens"), list) or not doc["itens"]:
        recusar("não é um catálogo de perfis dos fabricantes")
    versao_tupla(str(doc.get("versao", "")))
    ids = set()
    for i in doc["itens"]:
        nome = f"{i.get('marca')} {i.get('produto')}"
        if not re.fullmatch(r"[a-z0-9-]{3,60}", str(i.get("id", ""))) or i["id"] in ids:
            recusar(f"{nome}: id vazio, inválido ou repetido")
        ids.add(i["id"])
        if i.get("material") not in ("PLA", "PETG", "ABS", "ASA", "TPU", "PA", "PC"):
            recusar(f"{nome}: material desconhecido {i.get('material')!r}")
        if not str(i.get("fonte", "")).startswith("https://"):
            recusar(f"{nome}: sem link https da fonte do fabricante")
        for campo, minimo, maximo in (("bico", 150, 320), ("mesa", 0, 130)):
            v = i.get(campo) or {}
            if v.get("origem") not in ORIGENS:
                recusar(f"{nome}: {campo} sem origem válida")
            if v.get("origem") == "generico":
                if v.get("valor") is not None:
                    recusar(f"{nome}: {campo} genérico não leva número")
                continue
            if not _numero(v.get("valor")) or not minimo <= v["valor"] <= maximo:
                recusar(f"{nome}: {campo} fora da faixa {minimo}-{maximo} °C")
            f = v.get("faixa")
            if not (isinstance(f, list) and len(f) == 2 and all(_numero(x) for x in f) and f[0] <= v["valor"] <= f[1]):
                recusar(f"{nome}: {campo} = {v['valor']} fora da faixa publicada {f}")
        fan = i.get("ventoinha") or {}
        if fan.get("origem") not in ORIGENS:
            recusar(f"{nome}: ventoinha sem origem válida")
        if fan.get("origem") != "generico":
            f = fan.get("faixa")
            if not (isinstance(f, list) and len(f) == 2 and all(_numero(x) and 0 <= x <= 100 for x in f) and f[0] <= f[1]):
                recusar(f"{nome}: ventoinha fora de 0-100%")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--repo", type=Path, required=True, help="git do Filuna Slicer")
    ap.add_argument("--ref", required=True, help="commit com o catálogo revisado")
    ap.add_argument("--canal", choices=CANAIS, default="beta")
    ap.add_argument("--destino", type=Path, default=Path("/var/lib/filuna-v2/modulos"))
    ap.add_argument("--chave", type=Path, default=Path("/root/.filuna-modulos/ed25519.pem"))
    ns = ap.parse_args()

    raiz = ns.destino / "perfis-fabricante"
    raiz.mkdir(parents=True, exist_ok=True)
    trava = open(raiz / ".publicar.lock", "w")
    try:
        fcntl.flock(trava, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        print("RECUSADO: outra publicação está em andamento", file=sys.stderr)
        return 3

    commit = subprocess.run(["git", "-C", str(ns.repo), "rev-parse", ns.ref], capture_output=True, text=True).stdout.strip()
    bruto = subprocess.run(["git", "-C", str(ns.repo), "show", f"{ns.ref}:{ARQUIVO}"], capture_output=True)
    if bruto.returncode != 0 or not commit:
        recusar(f"{ARQUIVO} não existe no commit {ns.ref}")
    try:
        doc = json.loads(bruto.stdout)
    except ValueError as e:
        recusar(f"{ARQUIVO} não é JSON válido: {e}")
    conferir(doc)
    nova = versao_tupla(doc["versao"])
    for canal in CANAIS:
        atual = raiz / f"{canal}.json"
        if canal == ns.canal and atual.is_file():
            antiga = json.loads(atual.read_text(encoding="utf-8")).get("versao", "0.0.0")
            if nova <= versao_tupla(antiga):
                recusar(f"versão {doc['versao']} não é maior que a publicada no canal {canal} ({antiga})")

    doc["commit"] = commit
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
        log.write(json.dumps({"em": doc["gerado_em"], "versao": doc["versao"], "canal": ns.canal, "commit": commit,
                              "itens": len(doc["itens"])}, ensure_ascii=False) + "\n")
    print(f"Publicado: perfis dos fabricantes {doc['versao']} ({len(doc['itens'])} itens) no canal {ns.canal}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
