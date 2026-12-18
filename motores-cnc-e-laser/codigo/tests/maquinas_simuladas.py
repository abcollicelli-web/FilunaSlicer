#!/usr/bin/env python3
"""Filuna CAM - testa cada máquina caseira pelo caminho que ela usa de verdade, com a máquina virtual.

Para cada perfil: liga o emulador como porta serial (cabo USB) e, se a máquina tem Wi-Fi, como Wi-Fi
local; faz o ensaio na própria máquina ($C: confere tudo sem mover); manda o trabalho inteiro; e depois
manda de novo e aperta "parar" no meio. Confere que o que a
máquina fez é igual ao trabalho, sem estouro de memória e sem erro. Linux e macOS.

Uso: maquinas_simuladas.py <filuna-cam> <pasta profiles> <pasta com <id>.gcode> <pasta de saída> [id ...]
"""
import json
import os
import random
import re
import subprocess
import sys
import time

CAM, PERFIS, TRABALHOS, SAIDA = sys.argv[1:5]
SO = sys.argv[5:]
os.makedirs(SAIDA, exist_ok=True)


def perfil(pid):
    d = json.load(open(os.path.join(PERFIS, 'maquinas', pid + '.json')))
    if d.get('herda'):
        base = perfil(d['herda'])
        for k, v in d.items():
            if isinstance(v, dict) and isinstance(base.get(k), dict):
                base[k] = {**base[k], **v}
            else:
                base[k] = v
        return base
    return d


def comprimento_esperado(gc, laser):
    """Quanto a máquina deveria queimar (laser) segundo o G-code, para comparar."""
    if not laser:
        return None
    x = y = 0.0
    s = 0.0
    ligado = False
    tot = 0.0
    for raw in open(gc):
        l = raw.split(';')[0].strip().upper()
        if not l:
            continue
        w = dict((m[0], float(m[1:])) for m in re.findall(r'[A-Z]-?[\d.]+', l))
        if w.get('M') in (3, 4):
            ligado = True
        if w.get('M') in (5, 2):
            ligado = False
        if 'S' in w:
            s = w['S']
        if w.get('G') in (0, 1) and ('X' in w or 'Y' in w):
            nx, ny = w.get('X', x), w.get('Y', y)
            if w['G'] == 1 and ligado and s > 0:
                tot += ((nx - x) ** 2 + (ny - y) ** 2) ** 0.5
            x, y = nx, ny
    return round(tot, 1)


def rodar(pid, caminho, parar_em=None, ensaio=False):
    gc = os.path.join(TRABALHOS, pid + '.gcode')
    nome = f'{pid}-{caminho}' + ('-parar' if parar_em else '') + ('-ensaio' if ensaio else '')
    emu = [CAM, 'emulador', '--maquina', pid, '--perfis', PERFIS, '--uma-vez', '--velocidade', '25',
           '--resultado', os.path.join(SAIDA, nome + '-feito.svg')]
    if caminho == 'usb':
        emu.append('--pty')
    else:
        porta = random.randint(20000, 40000)
        emu += ['--tcp', str(porta)]
    e = subprocess.Popen(emu, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    pronta = e.stdout.readline()
    if caminho == 'usb':
        alvo = 'usb:' + re.search(r'(/dev/\S+)', pronta).group(1)
    else:
        alvo = f'wifi:127.0.0.1:{porta}'
    env = subprocess.Popen([CAM, 'enviar', gc, '--maquina', pid, '--perfis', PERFIS, '--conexao', alvo, '--json',
                            '--controle', '--referenciar'] + (['--ensaio'] if ensaio else []),
                           stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    res = None
    pausas = 0
    parou = False
    inicio = time.time()
    for l in env.stdout:
        ev = json.loads(l)
        tipo = ev.get('evento')
        if tipo == 'pausado' or tipo == 'pausa':
            if tipo == 'pausa':
                pausas += 1
            env.stdin.write('continuar\n')
            env.stdin.flush()
        elif tipo == 'progresso' and parar_em and not parou and ev['linha'] >= parar_em * ev['total']:
            env.stdin.write('parar\n')
            env.stdin.flush()
            parou = True
        elif tipo == 'resultado':
            res = ev['resultado']
    env.wait(timeout=300)
    saida_emu = e.communicate(timeout=60)[0].strip().splitlines()
    resumo = json.loads(saida_emu[-1]) if saida_emu and saida_emu[-1].startswith('{') else {}
    return {
        'caminho': caminho, 'parar': bool(parar_em), 'ensaio': ensaio,
        'ensaio_resultado': res and res.get('ensaio'), 'codigo': res and res['codigo'], 'ok': bool(res and res['ok']),
        'linhas': res and res['linhas_confirmadas'], 'total_linhas': res and res['total_linhas'],
        'boas_vindas': res and res.get('maquina', {}).get('boas_vindas', ''),
        'buffer_rx': res and res.get('maquina', {}).get('buffer_rx'),
        'tempo_maquina_s': resumo.get('tempo_s'), 'feito_mm': resumo.get('comprimento_trabalho_mm'),
        'estouros': resumo.get('estouros_buffer'), 'estado_final': resumo.get('estado_final'),
        'eventos_ruins': [x['texto'] for x in resumo.get('eventos', []) if x['tipo'] in ('erro', 'alarme')],
        'pausas': pausas, 'segundos_reais': round(time.time() - inicio, 1),
    }


ids = SO or sorted(f[:-6] for f in os.listdir(TRABALHOS) if f.endswith('.gcode')
                   and os.path.exists(os.path.join(PERFIS, 'maquinas', f[:-6] + '.json')))
todos = []
falhas = 0
for pid in ids:
    p = perfil(pid)
    laser = 'laser' in p
    caminhos = [c for c in (p.get('conexao', {}).get('tipos') or ['usb']) if c in ('usb', 'wifi')]
    esperado = comprimento_esperado(os.path.join(TRABALHOS, pid + '.gcode'), laser)
    item = {'id': pid, 'nome': p.get('nome', pid), 'tipo': 'laser' if laser else 'cnc',
            'dialeto': p.get('controlador', {}).get('dialeto', 'grbl'), 'caminhos': caminhos,
            'esperado_mm': esperado, 'rodadas': []}
    for c in caminhos:
        item['rodadas'].append(rodar(pid, c))
    item['rodadas'].insert(0, rodar(pid, caminhos[0], ensaio=True))
    item['rodadas'].append(rodar(pid, caminhos[0], parar_em=0.5))
    for r in item['rodadas']:
        if r['ensaio']:
            # O Marlin não tem modo de ensaio: o certo é o Filuna dizer isso e não mandar nada.
            if item['dialeto'] == 'marlin':
                r['passou'] = r['codigo'] == 'sem_ensaio' and not r['feito_mm']
            else:
                r['passou'] = (r['ok'] and r['linhas'] == r['total_linhas'] and not r['feito_mm'] and not r['estouros']
                               and bool(r['ensaio_resultado']) and r['ensaio_resultado'].get('saiu_do_modo'))
        elif r['parar']:
            r['passou'] = r['codigo'] == 'parado' and r['linhas'] < r['total_linhas'] and not r['estouros']
        else:
            r['passou'] = (r['ok'] and r['linhas'] == r['total_linhas'] and not r['estouros'] and not r['eventos_ruins']
                           and (esperado is None or abs((r['feito_mm'] or 0) - esperado) <= 1.0))
        falhas += not r['passou']
        print(f"{'ok ' if r['passou'] else 'FALHOU'} {pid:28} {r['caminho']:4} {'ensaio' if r['ensaio'] else 'parar' if r['parar'] else 'tudo':6} "
              f"{r['codigo']:8} {r['linhas']}/{r['total_linhas']} feito {r['feito_mm']} mm (esperado {esperado}) "
              f"máquina {r['tempo_maquina_s']} s")
    todos.append(item)
json.dump({'maquinas': todos, 'falhas': falhas}, open(os.path.join(SAIDA, 'resultado.json'), 'w'), ensure_ascii=False,
          indent=1)
print(f'{len(todos)} máquinas, {sum(len(m["rodadas"]) for m in todos)} envios, {falhas} falha(s)')
sys.exit(1 if falhas else 0)
