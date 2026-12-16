"""Impressora simulada + gerador 'continuar sem a peça' + conferência de camadas. Estudo (nada vai para impressora real)."""
import math, re, random, sys, time, collections
RE = re.compile(r'([XYZEF])(-?\d*\.?\d+)')

def carregar(caminho):
    return open(caminho, errors='ignore').read().split('\n')

def executar(linhas, ini=None):
    """Roda o G-code numa impressora simulada. Devolve por linha: tempo acumulado, camada, objeto; e o extrudado por (objeto, camada)."""
    x = y = z = 0.0; f = 3000.0; t = 0.0; cam = 0; obj = None; retr = 0.0
    if ini: x, y, z, cam = ini
    tempos = []; conta = collections.Counter(); info = []
    for ln in linhas:
        if ln.startswith(';LAYER_CHANGE'): cam += 1
        elif ln.startswith('EXCLUDE_OBJECT_START'): obj = ln.split('NAME=')[1].strip()
        elif ln.startswith('EXCLUDE_OBJECT_END'): obj = None
        elif ln.startswith(('G1 ', 'G0 ')):
            p = {k: float(v) for k, v in RE.findall(ln.split(';')[0])}
            if 'F' in p: f = p['F']
            nx, ny, nz = p.get('X', x), p.get('Y', y), p.get('Z', z); e = p.get('E', 0.0)
            d = math.dist((x, y, z), (nx, ny, nz))
            if d > 0: t += d / (f / 60.0)
            elif e: t += abs(e) / (f / 60.0)
            if e < 0 and d == 0: retr += e
            elif e > 0 and d == 0: retr = min(0.0, retr + e)
            elif e > 0: conta[(obj, cam)] += e
            x, y, z = nx, ny, nz
        tempos.append(t); info.append((cam, obj, x, y, z, retr))
    return tempos, info, conta

MODAIS = ('M106', 'M107', 'M104', 'M109', 'M140', 'M190', 'M204', 'SET_VELOCITY_LIMIT', 'M220', 'M221', 'SET_PRESSURE_ADVANCE')

def gerar(linhas, info, linha_ini, excluidos, camada_inteira=None):
    """Arquivo novo: começa em linha_ini, sem as peças excluídas. Mantém trocas de camada e sobe o Z certo antes de voltar."""
    t0 = time.perf_counter()
    cam, obj, x, y, z, retr = info[linha_ini - 1] if linha_ini else (0, None, 0, 0, 0, 0)
    estado = {}
    for ln in linhas[:linha_ini]:
        for m in MODAIS:
            if ln.startswith(m): estado[m] = ln
    fora = ['; FILUNA continuar sem a peca: ' + ','.join(excluidos), 'M83', 'G90', *estado.values(),
            f'G1 Z{z + 5:.3f} F600 ; primeiro sobe, so depois anda', f'G1 X{x:.3f} Y{y:.3f} F12000', f'G1 Z{z:.3f} F600']
    if obj and obj not in excluidos: fora.append('EXCLUDE_OBJECT_START NAME=' + obj)
    pulando = obj in excluidos; r_ini = retr; r = retr
    for ln in linhas[linha_ini:]:
        if ln.startswith('EXCLUDE_OBJECT_START'):
            pulando = ln.split('NAME=')[1].strip() in excluidos; r_ini = r
            if pulando: continue
        elif ln.startswith('EXCLUDE_OBJECT_END'):
            if pulando:
                pulando = False
                if abs(r - r_ini) > 1e-6: fora.append(f'G1 E{r_ini - r:.3f} F1800 ; acerta a retracao da peca pulada'); r = r_ini
                continue
        if ln.startswith(('G1 ', 'G0 ')):
            p = {k: float(v) for k, v in RE.findall(ln.split(';')[0])}
            e = p.get('E', 0.0); mov = any(k in p for k in 'XY')
            if pulando:
                if 'Z' in p and not e: fora.append(f"G1 Z{p['Z']:.3f}" + (f" F{p['F']:.0f}" if 'F' in p else ''))
                elif e and not mov: r = min(0.0, r + e) if e > 0 else r + e   # só acompanha a conta, não emite
                continue
            if e and not mov: r = min(0.0, r + e) if e > 0 else r + e
        fora.append(ln)
    return [l for l in fora if l is not None], time.perf_counter() - t0

def conferir(orig, antes, depois, excluidos, cam_falha):
    """Compara o que cada peça boa recebeu (antes da pausa + arquivo novo) com o original, camada por camada."""
    ruins = []; fantasma = 0.0
    for (o, c), e in orig.items():
        if o is None: continue
        tot = antes.get((o, c), 0) + depois.get((o, c), 0)
        if o in excluidos:
            fantasma += depois.get((o, c), 0); continue
        if abs(tot - e) > 0.02 * e + 0.01: ruins.append((o.split('.')[0], c, round(tot / e, 2)))
    return ruins, fantasma

PERIGO = ('G28', 'G29', 'BED_MESH_CALIBRATE', 'Z_TILT', 'QUAD_GANTRY', 'PROBE', 'G32', 'AUTO_LEVEL', 'CLEAN_NOZZLE', 'M729')

def impressora_falsa(novo, z_pecas, guarda_posicao):
    """Regras de uma impressora tipo Klipper ao comecar um arquivo. Devolve (ok, motivo).
    guarda_posicao=False: ela esqueceu onde o bico esta (motores desligados depois do Parar)."""
    z = z_pecas if guarda_posicao else None; andou_xy = False
    for ln in novo:
        c = ln.split(';')[0].strip()
        if not c: continue
        cmd = c.split()[0]
        if any(cmd.startswith(p) for p in PERIGO): return False, f'BATERIA: comando {cmd} com pecas na mesa'
        if cmd in ('G0', 'G1'):
            p = {k: float(v) for k, v in RE.findall(c)}
            if z is None: return False, 'TRAVA: impressora recusa mover sem saber a posicao (pediria calibrar)'
            if ('X' in p or 'Y' in p) and not andou_xy:
                if z < z_pecas + 2: return False, f'BATERIA: andou de lado na altura {z:.2f} com pecas de {z_pecas:.2f}'
                andou_xy = True
            if 'Z' in p:
                if p['Z'] < z_pecas - 0.001 and p.get('E', 0) == 0 and andou_xy is False: return False, 'BATERIA: desceu abaixo da peca'
                z = p['Z']
    return True, 'ok'
