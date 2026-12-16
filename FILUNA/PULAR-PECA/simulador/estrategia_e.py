"""Estratégia E: 'pausar em cima da peça ruim'. A impressora só informa a posição do bico (X,Y) de tempos em tempos.
O Filuna manda PAUSAR quando vê o bico entrar na peça ruim. Se a parada cair dentro do bloco da peça ruim, o Filuna sabe
exatamente o que cada peça boa já recebeu: tudo antes do bloco está feito, tudo depois não. Camada fechada, sem dobra."""
import sys, random, bisect, collections, statistics as st
from sim import *
G = sys.argv[1]; NS = int(sys.argv[2]); ESC = float(sys.argv[3]) if len(sys.argv) > 3 else 1.68
L = carregar(G); T, I, C = executar(L); T = [t * ESC for t in T]
objs = sorted({o for o, _ in C if o})
# blocos: (linha_ini, linha_fim, objeto, camada)
blocos = []; ini = None
for i, ln in enumerate(L):
    if ln.startswith('EXCLUDE_OBJECT_START'): ini = (i, ln.split('NAME=')[1].strip())
    elif ln.startswith('EXCLUDE_OBJECT_END') and ini: blocos.append((ini[0], i, ini[1], I[i][0])); ini = None
dur = [T[b[1]] - T[b[0]] for b in blocos]
print(f'{G}: {len(objs)} pecas; cada visita do bico a uma peca dura em media {st.mean(dur):.1f} s (menor {min(dur):.1f} s)')
def parcial(n): return executar(L[:n])[2]
for nome, per, lat in (('leitura a cada 1,0 s, pausa demora 0,3-1,5 s', 1.0, (0.3, 1.5)), ('leitura a cada 0,5 s, pausa demora 0,3-1,0 s', 0.5, (0.3, 1.0)), ('leitura a cada 2,0 s, pausa demora 0,5-3,0 s', 2.0, (0.5, 3.0))):
    random.seed(11); res = collections.Counter(); esp = []
    for k in range(NS):
        ruim = random.choice(objs); t_pedido = random.uniform(0.08, 0.9) * T[-1]
        fase = random.uniform(0, per); achou = None
        for b in blocos:                                   # proxima visita a peca ruim vista por uma leitura
            if b[2] != ruim or T[b[1]] < t_pedido: continue
            n_leit = int((T[b[0]] - fase) // per) + 1; t_leit = fase + n_leit * per
            if t_leit < t_pedido: t_leit += per * int((t_pedido - t_leit) // per + 1)
            if t_leit <= T[b[1]]: achou = (b, t_leit); break
        if not achou: res['nao achou'] += 1; continue
        b, t_leit = achou; t_para = t_leit + random.uniform(*lat); n = bisect.bisect(T, t_para); esp.append(t_para - t_pedido)
        if n <= b[1]:                                      # parou dentro do bloco da peca ruim
            novo, _ = gerar(L, I, b[1] + 1, [ruim]); antes = parcial(b[1] + 1)
            antes = collections.Counter({k2: v for k2, v in antes.items() if k2[0] != ruim} | {k2: v for k2, v in C.items() if k2[0] == ruim and k2[1] < b[3]})
            dep = executar(novo, (0, 0, I[b[1]][4], I[b[1]][0]))[2]
            r, f = conferir(C, parcial(b[1] + 1), dep, [ruim], b[3])
            res['PERFEITA (parou em cima da peca ruim)' if not r and f == 0 else 'ERRO DE CONTA'] += 1
        else:
            res['passou do ponto (caiu numa peca boa): Filuna percebe e nao continua sozinho'] += 1
    print(f'  [{nome}]'); [print(f'     {v:4d}/{NS}  {k2}') for k2, v in res.most_common()]
    print(f'     espera entre o cliente pedir e a impressora parar: media {st.mean(esp):.0f} s, pior {max(esp):.0f} s')
