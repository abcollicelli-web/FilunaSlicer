#!/usr/bin/env python3
"""Treina a "cabeça" da IA da câmera do Filuna Slicer (update 2.5.107, item 7) e mede o resultado.

O programa já traz o modelo base (resources/web/filuna/ia/mobilenetv2-caracteristicas.onnx: MobileNetV2 da OpenCV Zoo,
Apache-2.0, cortado antes da última camada, 1280 características). Aqui só se treina uma camada linear em cima
(regressão logística com as classes equilibradas), em numpy, sem placa de vídeo. A saída é a cabeça em JSON, que o
publicar_modelo.py assina e o Slicer baixa.

Classes (nesta ordem; "ok" é sempre a primeira): ok, espaguete, peca_solta, bolha_bico, empenamento.

Dados de entrada (--dados, pode repetir; cada um com a licença dita em --licenca, que vai para dentro do modelo):
  pasta/<classe>/*.jpg|png       uma pasta por classe
  pasta exportada do Roboflow no formato YOLO (data.yaml + */images + */labels) com --mapa "nome_no_dataset=classe,..."
  (quadro sem caixa = ok; com caixas = a classe da maior caixa)

Só use dados cuja licença permite uso comercial (CC BY 4.0, CC0, MIT, Apache-2.0, ou fotos próprias da Filuna).

  python3 treinar.py --dados fdm=/dados/fdm-sw9eb --mapa "Curling_Spagetti=espaguete,Blobs=bolha_bico,Warping=empenamento,Without deffect=ok" \
      --licenca fdm="CC BY 4.0, Roboflow fdm-sw9eb" --versao 1.0.0 --saida cabeca.json --relatorio relatorio.json

O relatório traz, na parte separada para teste (20%, nunca usada no treino): acertos por classe, alarmes falsos em
quadros bons para cada sensibilidade e o tempo de CPU por quadro.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import random
import sys
import time
from pathlib import Path

import numpy as np
import onnxruntime as ort
from PIL import Image

CLASSES = ["ok", "espaguete", "peca_solta", "bolha_bico", "empenamento"]
LADO = 224
MEDIA = np.array([0.485, 0.456, 0.406], dtype=np.float32)
DESVIO = np.array([0.229, 0.224, 0.225], dtype=np.float32)
ALARME_MAX = {"baixa": 0.01, "media": 0.03, "alta": 0.08}  # alarme falso aceito em quadros bons, por quadro
SEGUIDOS = {"baixa": 3, "media": 2, "alta": 2}
EXT = {".jpg", ".jpeg", ".png", ".webp", ".bmp"}


def modelo_base() -> Path:
    return Path(__file__).resolve().parents[2] / "resources/web/filuna/ia/mobilenetv2-caracteristicas.onnx"


def preparar(img: Image.Image) -> np.ndarray:
    """Igual à tela: imagem (já recortada na zona da mesa) reduzida para 224x224, RGB, normalizada como no ImageNet."""
    a = np.asarray(img.convert("RGB").resize((LADO, LADO), Image.BILINEAR), dtype=np.float32) / 255.0
    return ((a - MEDIA) / DESVIO).transpose(2, 0, 1)


def ler_pastas(raiz: Path) -> list[tuple[Path, str]]:
    out = []
    for c in CLASSES:
        d = raiz / c
        if d.is_dir():
            out += [(p, c) for p in sorted(d.rglob("*")) if p.suffix.lower() in EXT]
    return out


def ler_yolo(raiz: Path, mapa: dict[str, str]) -> list[tuple[Path, str]]:
    import re
    yaml = (raiz / "data.yaml").read_text(encoding="utf-8")
    m = re.search(r"names:\s*\[(.*?)\]", yaml, re.S)
    if m:
        nomes = [x.strip().strip("'\"") for x in m.group(1).split(",")]
    else:  # lista em linhas "- nome" ou "0: nome"
        bloco = yaml.split("names:", 1)[1]
        nomes = [re.sub(r"^\s*(-|\d+:)\s*", "", l).strip().strip("'\"") for l in bloco.splitlines() if re.match(r"^\s*(-|\d+:)", l)]
    out = []
    for img in sorted(raiz.rglob("*")):
        if img.suffix.lower() not in EXT or img.parent.name != "images":
            continue
        lab = img.parent.parent / "labels" / (img.stem + ".txt")
        caixas = []
        if lab.is_file():
            for l in lab.read_text().split("\n"):
                p = l.split()
                if len(p) >= 5:
                    caixas.append((float(p[3]) * float(p[4]), nomes[int(p[0])]))
        if not caixas:
            classe = mapa.get("", "ok")
        else:
            classe = mapa.get(max(caixas)[1])
        if classe in CLASSES:
            out.append((img, classe))
    return out


def caracteristicas(sessao, arquivos: list[Path], lote: int = 16) -> tuple[np.ndarray, float]:
    feats, t = [], 0.0
    for i in range(0, len(arquivos), lote):
        x = np.stack([preparar(Image.open(p)) for p in arquivos[i:i + lote]])
        t0 = time.process_time()
        feats.append(sessao.run(None, {"input": x})[0])
        t += time.process_time() - t0
    return np.concatenate(feats), t / max(1, len(arquivos))


def treinar(x: np.ndarray, y: np.ndarray, k: int, l2: float = 1e-3, passos: int = 3000, taxa: float = 0.5) -> tuple[np.ndarray, np.ndarray]:
    n, d = x.shape
    cont = np.bincount(y, minlength=k).astype(np.float64)
    peso = (n / (k * np.maximum(cont, 1)))[y]  # classes equilibradas
    w, b = np.zeros((k, d)), np.zeros(k)
    alvo = np.eye(k)[y]
    for _ in range(passos):
        z = x @ w.T + b
        z -= z.max(1, keepdims=True)
        p = np.exp(z)
        p /= p.sum(1, keepdims=True)
        g = (p - alvo) * peso[:, None] / peso.sum()
        w -= taxa * (g.T @ x + l2 * w)
        b -= taxa * g.sum(0)
    return w, b


def prever(x, w, b):
    z = x @ w.T + b
    z -= z.max(1, keepdims=True)
    p = np.exp(z)
    return p / p.sum(1, keepdims=True)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--dados", action="append", required=True, help="nome=pasta")
    ap.add_argument("--mapa", action="append", default=[], help='"nome_no_dataset=classe,..." (YOLO); vale para todos')
    ap.add_argument("--licenca", action="append", default=[], help='nome="licença e fonte"')
    ap.add_argument("--versao", required=True)
    ap.add_argument("--saida", type=Path, required=True)
    ap.add_argument("--relatorio", type=Path, required=True)
    ap.add_argument("--semente", type=int, default=7)
    ns = ap.parse_args()

    mapa = {}
    for m in ns.mapa:
        for par in m.split(","):
            if "=" in par:
                a, c = par.split("=", 1)
                mapa[a.strip()] = c.strip()
    licencas = dict(l.split("=", 1) for l in ns.licenca)
    itens: list[tuple[Path, str, str]] = []
    for d in ns.dados:
        nome, pasta = d.split("=", 1)
        if nome not in licencas:
            print(f"RECUSADO: diga a licença de {nome} com --licenca {nome}=\"...\"", file=sys.stderr)
            return 4
        raiz = Path(pasta)
        lista = ler_yolo(raiz, mapa) if (raiz / "data.yaml").is_file() else ler_pastas(raiz)
        itens += [(p, c, nome) for p, c in lista]
    cont = {c: sum(1 for _, x, _ in itens if x == c) for c in CLASSES}
    print("quadros por classe:", cont)
    if cont["ok"] < 20 or sum(1 for c in CLASSES[1:] if cont[c] >= 20) == 0:
        print("RECUSADO: poucos quadros (precisa de 20 bons e 20 de pelo menos uma falha)", file=sys.stderr)
        return 4
    classes = ["ok"] + [c for c in CLASSES[1:] if cont[c] >= 20]  # classe sem dados suficientes fica de fora

    random.Random(ns.semente).shuffle(itens)
    itens = [i for i in itens if i[1] in classes]
    corte = int(len(itens) * 0.8)
    treino, teste = itens[:corte], itens[corte:]

    base = modelo_base()
    so = ort.SessionOptions()
    so.intra_op_num_threads = 1
    sessao = ort.InferenceSession(str(base), so, providers=["CPUExecutionProvider"])
    xt, _ = caracteristicas(sessao, [p for p, _, _ in treino])
    xv, cpu_quadro = caracteristicas(sessao, [p for p, _, _ in teste])
    yt = np.array([classes.index(c) for _, c, _ in treino])
    yv = np.array([classes.index(c) for _, c, _ in teste])
    media, desvio = xt.mean(0), xt.std(0) + 1e-6
    w, b = treinar((xt - media) / desvio, yt, len(classes))
    pv = prever((xv - media) / desvio, w, b)

    # limiar de cada sensibilidade: o menor que deixa o alarme falso (quadro bom com alguma falha acima dele) no alvo
    bons = pv[yv == 0, 1:].max(1) if (yv == 0).any() else np.zeros(1)
    limiares = {}
    for s, alvo in ALARME_MAX.items():
        limiares[s] = float(min(0.99, max(0.5, np.quantile(bons, 1 - alvo))))
    rel = {"versao": ns.versao, "classes": classes, "quadros": cont, "treino": len(treino), "teste": len(teste),
           "cpu_ms_por_quadro": round(cpu_quadro * 1000, 1), "limiares": limiares, "por_sensibilidade": {}}
    for s, lim in limiares.items():
        melhor = pv[:, 1:].argmax(1) + 1
        conf = pv[np.arange(len(pv)), melhor]
        avisa = conf >= lim
        r = {"alarme_falso_em_quadro_bom": round(float(avisa[yv == 0].mean()) if (yv == 0).any() else 0.0, 3)}
        for j, c in enumerate(classes[1:], 1):
            sel = yv == j
            if sel.any():
                r[f"acerto_{c}"] = round(float((avisa[sel] & (melhor[sel] == j)).mean()), 3)
                r[f"avisou_{c}_como_outra_falha"] = round(float((avisa[sel] & (melhor[sel] != j)).mean()), 3)
        rel["por_sensibilidade"][s] = r
    mat = np.zeros((len(classes), len(classes)), dtype=int)
    for a, p in zip(yv, pv.argmax(1)):
        mat[a, p] += 1
    rel["matriz_confusao(linha=real,coluna=previsto)"] = mat.tolist()

    sha = hashlib.sha256(base.read_bytes()).hexdigest()
    cabeca = {"tipo": "camera_ia_modelo", "versao": ns.versao, "base": "mobilenetv2-caracteristicas", "base_sha256": sha,
              "dimensao": int(xt.shape[1]), "classes": classes,
              "media": [round(float(v), 6) for v in media], "desvio": [round(float(v), 6) for v in desvio],
              "pesos": [[round(float(v), 6) for v in linha] for linha in w], "vies": [round(float(v), 6) for v in b],
              "limiares": {k: round(v, 4) for k, v in limiares.items()}, "seguidos": SEGUIDOS,
              "dados": [{"nome": n, "licenca": licencas[n], "quadros": sum(1 for _, _, x in itens if x == n)} for n in licencas],
              "metricas": rel["por_sensibilidade"]}
    ns.saida.write_text(json.dumps(cabeca, ensure_ascii=False), encoding="utf-8")
    ns.relatorio.write_text(json.dumps(rel, ensure_ascii=False, indent=1), encoding="utf-8")
    print(json.dumps(rel, ensure_ascii=False, indent=1))
    return 0


if __name__ == "__main__":
    sys.exit(main())
