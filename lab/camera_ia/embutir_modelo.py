#!/usr/bin/env python3
"""Coloca no programa a cabeça da vigia já publicada e assinada (reserva para quando não dá para baixar).

Lê <modulos>/camera-ia/todos.json + todos.json.sig (o que o servidor entrega em /api/slicer/v1/camera-ia/modelo),
confere a assinatura Ed25519 com a chave pública fixa no programa, confere o tipo, as classes, as medidas e o
base_sha256 contra o ONNX que vai no programa, e grava resources/web/filuna/ia/modelo.assinado.json no formato
{"documento": <texto exato>, "assinatura": <base64>}. Não assina nada: só copia o que já foi assinado e publicado.

  python3 lab/camera_ia/embutir_modelo.py [--modulos /var/lib/filuna-v2/modulos] [--repo .]

Saída 4: arquivo publicado ausente, assinatura inválida ou cabeça que não serve para o ONNX do programa.
Documentação: FILUNA/VIGIA-RESERVA-E-TIMELAPSE.md
"""
from __future__ import annotations

import argparse
import base64
import hashlib
import json
import sys
from pathlib import Path

CHAVE = "54e050b44876dfb8738a9913aa323f89b4df4cc20813ba8d7aa8e223706a43b1"  # a mesma de FilunaCameraIAModelo.cpp


def recusar(msg: str) -> None:
    print(f"RECUSADO: {msg}", file=sys.stderr)
    raise SystemExit(4)


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--modulos", default="/var/lib/filuna-v2/modulos")
    ap.add_argument("--repo", default=str(Path(__file__).resolve().parents[2]))
    a = ap.parse_args()

    origem = Path(a.modulos) / "camera-ia"
    doc_p, sig_p = origem / "todos.json", origem / "todos.json.sig"
    if not doc_p.is_file() or not sig_p.is_file():
        recusar(f"nada publicado no canal todos em {origem}")
    doc_b = doc_p.read_bytes()
    sig = sig_p.read_text(encoding="ascii").strip()

    from cryptography.exceptions import InvalidSignature
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PublicKey
    try:
        Ed25519PublicKey.from_public_bytes(bytes.fromhex(CHAVE)).verify(base64.b64decode(sig), doc_b)
    except (InvalidSignature, ValueError):
        recusar("assinatura não bate com a chave do programa")

    texto = doc_b.decode("utf-8")
    m = json.loads(texto)
    n = m.get("dimensao")
    classes = m.get("classes") or []
    if m.get("tipo") != "camera_ia_modelo" or len(classes) < 2 or classes[0] != "ok":
        recusar("não é uma cabeça da vigia")
    if len(m.get("pesos") or []) != len(classes) or any(len(l) != n for l in m["pesos"]):
        recusar("medidas dos pesos erradas")
    repo = Path(a.repo)
    ia = repo / "resources" / "web" / "filuna" / "ia"
    onnx = ia / "mobilenetv2-caracteristicas.onnx"
    if hashlib.sha256(onnx.read_bytes()).hexdigest() != m.get("base_sha256"):
        recusar("a cabeça foi treinada para outro modelo base (base_sha256 diferente do ONNX do programa)")

    destino = ia / "modelo.assinado.json"
    destino.write_text(json.dumps({"documento": texto, "assinatura": sig}, ensure_ascii=True), encoding="ascii")
    print(f"ok: cabeça {m.get('versao')} ({', '.join(classes)}) gravada em {destino}")


if __name__ == "__main__":
    main()
