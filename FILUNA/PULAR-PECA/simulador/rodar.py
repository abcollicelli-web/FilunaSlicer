import sys, random, statistics as st, collections
from sim import *
G = sys.argv[1]; NS = int(sys.argv[2]) if len(sys.argv) > 2 else 200
L = carregar(G); T, I, C = executar(L); tot = T[-1]
objs = sorted({o for o, _ in C if o}); ncam = max(c for _, c in C)
print(f'arquivo {G}: {len(L)} linhas, {len(objs)} pecas, {ncam} camadas, tempo simulado {tot/60:.1f} min (Orca disse 27m48s na mesa de 6)')
import bisect
def parcial(n):  # extrudado ate a linha n
    return executar(L[:n])[2]
random.seed(7); R = collections.defaultdict(list); tg = []
ini_cam = {}
for i, (c, *_r) in enumerate(I): ini_cam.setdefault(c, i)
for k in range(NS):
    t = random.uniform(0.08, 0.92) * tot; ex = [random.choice(objs)]
    n = bisect.bisect(T, t) + random.randint(4, 24)            # a impressora ainda esvazia a fila de movimentos
    cam = I[n - 1][0]; antes = parcial(n)
    # A) posicao exata (impressora informa a linha/byte)
    novo, dt = gerar(L, I, n, ex); tg.append(dt)
    dep = executar(novo, (I[n-1][2], I[n-1][3], I[n-1][4], cam))[2]
    R['A exata'].append(conferir(C, antes, dep, ex, cam))
    # B) so sabe a camada: refaz a camada inteira
    nb = ini_cam[cam]; novo, _ = gerar(L, I, nb, ex); dep = executar(novo, (0, 0, I[nb][4], I[nb-1][0] if nb else 0))[2]
    R['B refaz a camada'].append(conferir(C, antes, dep, ex, cam))
    # C) so sabe a camada: pula para a proxima
    nc = ini_cam.get(cam + 1, len(L) - 1); novo, _ = gerar(L, I, nc, ex); dep = executar(novo, (0, 0, I[nc][4], cam))[2]
    R['C pula para a proxima'].append(conferir(C, antes, dep, ex, cam))
    # D) espera a virada de camada e pausa (atraso 0,5 a 3 s); refaz a camada que mal comecou
    nv = ini_cam.get(cam + 1)
    if nv:
        nd = bisect.bisect(T, T[nv] + random.uniform(0.5, 3.0)); antesd = parcial(nd)
        novo, _ = gerar(L, I, nv, ex); dep = executar(novo, (0, 0, I[nv][4], cam))[2]
        R['D espera virar a camada'].append(conferir(C, antesd, dep, ex, cam))
for nome, rs in R.items():
    ok = sum(1 for r, f in rs if not r and f == 0)
    falt = sum(1 for r, f in rs for x in r if x[2] < 0.98); dup = sum(1 for r, f in rs for x in r if x[2] > 1.02)
    pior_d = max([x[2] for r, f in rs for x in r if x[2] > 1] or [1]); pior_f = min([x[2] for r, f in rs for x in r if x[2] < 1] or [1])
    fant = sum(1 for r, f in rs if f > 0)
    print(f'{nome:26s} perfeitas {ok:3d}/{len(rs)} | pecas-camada com falta {falt:4d} (pior {pior_f:.2f}) | com dobra {dup:4d} (pior {pior_d:.2f}) | imprimiu na peca pulada {fant}')
seg = collections.Counter()
random.seed(3)
for k in range(NS):
    n = random.randint(2000, len(L) - 2000); z = I[n-1][4]; novo, _ = gerar(L, I, n, [random.choice(objs)])
    seg['guarda a posicao: ' + impressora_falsa(novo, z, True)[1][:60]] += 1
    seg['esquece a posicao: ' + impressora_falsa(novo, z, False)[1][:60]] += 1
    seg['arquivo ORIGINAL religado do zero: ' + impressora_falsa(L, z, True)[1][:40]] += 1
for a, b in sorted(seg.items()): print(f'  impressora falsa | {a}: {b}/{NS}')
ESC = 27.8 / 16.5
cams = [T[ini_cam[c + 1]] - T[ini_cam[c]] for c in range(2, ncam - 1)]
print(f'tempo de uma camada (6 pecas pequenas): media {st.mean(cams)*ESC:.1f} s  -> cada peca espera isso entre camadas numa impressao normal')
print(f'tempo do Filuna para gerar o arquivo novo: media {st.mean(tg)*1000:.0f} ms, pior {max(tg)*1000:.0f} ms')
