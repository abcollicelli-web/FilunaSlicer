#!/usr/bin/env python3
"""Pares de treino "pedido em português → comandos do módulo Blender" para a IA Filuna (treino no Kaggle).

Cada par é um pedido de cliente (vários jeitos de falar) e a lista de comandos fixos que o roteiro
resources/filuna/blender/filuna_blender.py aceita. Todo par passa pelo validar() do próprio roteiro antes de entrar.

    python3 gerar_pares.py --saida pares.jsonl --quantidade 4000 --semente 7
"""
from __future__ import annotations

import argparse
import json
import os
import random
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "resources", "filuna", "blender"))
import filuna_blender  # noqa: E402

NOMES = ["Ana", "Léo", "Maria", "João", "Bia", "Luna", "Filuna", "Pedro", "Sofia", "Davi", "Clara", "Theo", "Alice", "Rafa", "Gabi"]


def caixa(r):
    l, p, a, e = r.choice([40, 50, 60, 80, 100, 120]), r.choice([30, 40, 50, 60, 80]), r.choice([20, 30, 40, 50, 60]), r.choice([1.6, 2, 2.4, 3])
    com_nome = r.random() < 0.5
    nome = r.choice(NOMES)
    pedido = r.choice(["Faz uma caixa de {l} por {p} com {a} de altura, parede de {e} mm",
                       "quero uma caixinha oca {l}x{p}x{a} mm, parede {e}",
                       "modele uma caixa aberta em cima de {l} x {p} x {a} milímetros com paredes de {e} mm",
                       "caixa {l} por {p}, altura {a}, espessura {e}"]).format(l=l, p=p, a=a, e=e)
    cmds = [{"op": "cubo", "nome": "caixa", "tam": [l, p, a]}, {"op": "cubo", "nome": "vazio", "tam": [l - 2 * e, p - 2 * e, a]},
            {"op": "mover", "nome": "vazio", "xyz": [0, 0, e]}, {"op": "booleana", "nome": "caixa", "com": "vazio", "operacao": "subtrair"}]
    if com_nome:
        pedido += r.choice([" e o nome {n} em relevo na frente", ", com {n} escrito na frente", " com o nome {n} na frente"]).format(n=nome)
        t = min(a * 0.4, l / (len(nome) * 0.7))
        cmds += [{"op": "texto", "nome": "nome", "texto": nome, "tamanho": round(t, 1), "profundidade": 1.2},
                 {"op": "girar", "nome": "nome", "graus": [90, 0, 0]},
                 {"op": "mover", "nome": "nome", "xyz": [0, -p / 2 - 0.5, a / 2]},
                 {"op": "booleana", "nome": "caixa", "com": "nome", "operacao": "unir"}]
    return pedido, cmds


def porta_lapis(r):
    d, a, e = r.choice([60, 70, 80, 90]), r.choice([80, 90, 100, 110]), r.choice([2, 2.4, 3])
    pedido = r.choice(["um porta-lápis redondo de {d} mm de diâmetro e {a} de altura",
                       "porta caneta cilíndrico, {d} de diâmetro, altura {a}, parede {e}",
                       "faz um copo para lápis com {a} mm de altura e {d} mm de largura"]).format(d=d, a=a, e=e)
    return pedido, [{"op": "cilindro", "nome": "copo", "raio": d / 2, "altura": a},
                    {"op": "cilindro", "nome": "vazio", "raio": d / 2 - e, "altura": a},
                    {"op": "mover", "nome": "vazio", "xyz": [0, 0, e]},
                    {"op": "booleana", "nome": "copo", "com": "vazio", "operacao": "subtrair"},
                    {"op": "chanfro", "nome": "copo", "largura": 0.8, "segmentos": 3}]


def placa_nome(r):
    nome = r.choice(NOMES)
    l, a, esp = r.choice([80, 100, 120, 150]), r.choice([30, 40, 50]), r.choice([3, 4, 5])
    pedido = r.choice(["placa com o nome {n}, {l} por {a} mm", "faz uma plaquinha de porta escrito {n}",
                       "letreiro {n} em cima de uma base de {l}x{a}", "placa de nome {n} com letras em relevo"]).format(n=nome, l=l, a=a)
    return pedido, [{"op": "cubo", "nome": "placa", "tam": [l, a, esp]}, {"op": "chanfro", "nome": "placa", "largura": 1, "segmentos": 3},
                    {"op": "texto", "nome": "nome", "texto": nome, "tamanho": round(min(a * 0.6, l / (len(nome) * 0.7)), 1), "profundidade": 2},
                    {"op": "mover", "nome": "nome", "xyz": [0, 0, esp]},
                    {"op": "booleana", "nome": "placa", "com": "nome", "operacao": "unir"}]


def chaveiro(r):
    nome = r.choice(NOMES)
    pedido = r.choice(["chaveiro com o nome {n}", "faz um chaveiro escrito {n} com furo para a argola", "chaveirinho {n}"]).format(n=nome)
    l = max(30, len(nome) * 8 + 12)
    return pedido, [{"op": "cubo", "nome": "base", "tam": [l, 16, 3]}, {"op": "chanfro", "nome": "base", "largura": 1.5, "segmentos": 4},
                    {"op": "cilindro", "nome": "furo", "raio": 2.5, "altura": 10}, {"op": "mover", "nome": "furo", "xyz": [-l / 2 + 5, 0, -3]},
                    {"op": "booleana", "nome": "base", "com": "furo", "operacao": "subtrair"},
                    {"op": "texto", "nome": "nome", "texto": nome, "tamanho": 9, "profundidade": 1.5},
                    {"op": "mover", "nome": "nome", "xyz": [3, 0, 3]}, {"op": "booleana", "nome": "base", "com": "nome", "operacao": "unir"}]


def vaso(r):
    d, a = r.choice([60, 80, 100]), r.choice([100, 120, 150])
    pedido = r.choice(["vaso redondo de {d} mm e {a} de altura", "faz um vaso cônico, boca de {d} mm, {a} de altura",
                       "vasinho para suculenta {d} por {a}"]).format(d=d, a=a)
    return pedido, [{"op": "cone", "nome": "vaso", "raio": d / 2 * 0.75, "raio_topo": d / 2, "altura": a},
                    {"op": "casca", "nome": "vaso", "espessura": 2},
                    {"op": "cilindro", "nome": "furo", "raio": 4, "altura": 10}, {"op": "mover", "nome": "furo", "xyz": [0, 0, -2]},
                    {"op": "booleana", "nome": "vaso", "com": "furo", "operacao": "subtrair"}]


def suporte_celular(r):
    ang = r.choice([60, 65, 70, 75])
    pedido = r.choice(["suporte de celular para mesa, inclinação de {g} graus", "faz um apoio de celular", "base para celular em pé {g}°"]).format(g=ang)
    return pedido, [{"op": "cubo", "nome": "base", "tam": [80, 70, 6]},
                    {"op": "cubo", "nome": "encosto", "tam": [80, 6, 90]}, {"op": "girar", "nome": "encosto", "graus": [90 - ang, 0, 0]},
                    {"op": "mover", "nome": "encosto", "xyz": [0, 10, 0]},
                    {"op": "cubo", "nome": "trava", "tam": [80, 6, 14]}, {"op": "mover", "nome": "trava", "xyz": [0, -25, 0]},
                    {"op": "booleana", "nome": "base", "com": "encosto", "operacao": "unir"},
                    {"op": "booleana", "nome": "base", "com": "trava", "operacao": "unir"},
                    {"op": "chanfro", "nome": "base", "largura": 1, "segmentos": 3}]


def organizador(r):
    n, d = r.choice([3, 4, 5, 6]), r.choice([20, 25, 30])
    pedido = r.choice(["organizador com {n} divisórias", "bandeja com {n} compartimentos de {d} mm", "porta treco com {n} repartições"]).format(n=n, d=d)
    l = n * d + 4
    cmds = [{"op": "cubo", "nome": "bandeja", "tam": [l, 60, 30]}]
    cmds += [{"op": "cubo", "nome": "furo", "tam": [d - 2, 56, 30]}, {"op": "mover", "nome": "furo", "xyz": [-l / 2 + 2 + d / 2, 0, 2]},
             {"op": "matriz", "nome": "furo", "quantidade": n, "passo": [d, 0, 0]},
             {"op": "booleana", "nome": "bandeja", "com": "furo", "operacao": "subtrair"}]
    return pedido, cmds


def esfera_furada(r):
    d = r.choice([20, 30, 40])
    pedido = r.choice(["uma bolinha de {d} mm com furo no meio para cordão", "conta de {d} mm furada", "pingente redondo {d} mm"]).format(d=d)
    return pedido, [{"op": "esfera", "nome": "bola", "raio": d / 2, "detalhe": 5}, {"op": "cilindro", "nome": "furo", "raio": 1.5, "altura": d + 4},
                    {"op": "mover", "nome": "furo", "xyz": [0, 0, -2]}, {"op": "booleana", "nome": "bola", "com": "furo", "operacao": "subtrair"}]


MODELOS = [caixa, porta_lapis, placa_nome, chaveiro, vaso, suporte_celular, organizador, esfera_furada]


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--saida", required=True)
    ap.add_argument("--quantidade", type=int, default=4000)
    ap.add_argument("--semente", type=int, default=7)
    a = ap.parse_args()
    r = random.Random(a.semente)
    vistos, n = set(), 0
    with open(a.saida, "w", encoding="utf-8") as f:
        while n < a.quantidade:
            pedido, cmds = r.choice(MODELOS)(r)
            for c in cmds:   # números redondos, como uma pessoa escreveria
                for k, v in list(c.items()):
                    if isinstance(v, float):
                        c[k] = round(v, 2)
                    elif isinstance(v, list):
                        c[k] = [round(x, 2) if isinstance(x, float) else x for x in v]
            filuna_blender.validar({"comandos": cmds})
            if pedido in vistos:
                continue
            vistos.add(pedido)
            f.write(json.dumps({"pedido": pedido, "comandos": cmds}, ensure_ascii=False) + "\n")
            n += 1
            if len(vistos) > a.quantidade * 50:
                break
    print(n, "pares")
    return 0


if __name__ == "__main__":
    sys.exit(main())
