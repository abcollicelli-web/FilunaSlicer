#!/usr/bin/env python3
"""Filuna CAM - testa o envio contra o firmware de verdade, compilado para o computador.

Usa o simulador oficial do GRBL (grbl-sim, que compila o código do GRBL 1.1h sem mudar uma linha do
controlador) no lugar da placa. Cada máquina recebe os ajustes ($$) do seu perfil e é ligada:
  - como porta serial (cabo USB): um pseudoterminal ligado à entrada e saída do simulador;
  - como Wi-Fi: uma porta de rede local que repassa os bytes, como faz a placa ESP32 das máquinas com Wi-Fi.
Para cada máquina: ensaio ($C), trabalho inteiro e "parar" no meio. Depois confere, pelos passos dos
motores e pelo PWM do laser que o próprio firmware gerou, quanto foi queimado.

Nada disso vai no programa do cliente: é só teste. O grbl-sim e o GRBL são GPL e ficam fora do repositório.

Também serve para o simulador oficial do grblHAL (github.com/grblHAL/Simulator, mesma interface): com
--placa grblhal, só as máquinas grblHAL são testadas. Esse simulador não mostra o PWM do laser nos passos,
então lá o comprimento queimado fica "não medido" e vale o resto (linhas, ensaio, parar).

Uso: simulador_oficial.py <grbl_sim.exe ou grblHAL_sim> <filuna-cam> <pasta profiles>
                          <pasta com <id>.gcode e <id>-envio.json> <pasta de saída>
                          [--velocidade N] [--placa grbl|grblhal] [id ...]
"""
import json
import math
import os
import pty
import random
import re
import select
import socket
import subprocess
import sys
import threading
import time
import tty

args = sys.argv[1:]
NUCLEO = int(os.environ.get('FILUNA_NUCLEO', '0'))  # primeiro núcleo a usar (para rodar duas vezes juntas)
TRAVA = threading.Lock()
vel = 4.0
if '--velocidade' in args:
    i = args.index('--velocidade')
    vel = float(args[i + 1])
    del args[i:i + 2]
PLACA = 'grbl'
if '--placa' in args:
    i = args.index('--placa')
    PLACA = args[i + 1]
    del args[i:i + 2]
FIRMWARE = {'grbl': 'GRBL 1.1h (grbl-sim)', 'grblhal': 'grblHAL (Simulator)'}[PLACA]
SIM, CAM, PERFIS, TRAB, SAIDA = [os.path.abspath(a) for a in args[:5]]
SO = args[5:]
os.makedirs(SAIDA, exist_ok=True)


def perfil(pid):
    d = json.load(open(os.path.join(PERFIS, 'maquinas', pid + '.json')))
    if d.get('herda'):
        base = perfil(d['herda'])
        for k, v in d.items():
            base[k] = {**base[k], **v} if isinstance(v, dict) and isinstance(base.get(k), dict) else v
        return base
    return d


class Placa:
    """O firmware GRBL rodando no computador, com a ligação escolhida."""

    def __init__(self, pasta, ajustes, caminho):
        os.makedirs(pasta, exist_ok=True)
        for f in ('EEPROM.DAT',):
            if os.path.exists(os.path.join(pasta, f)):
                os.remove(os.path.join(pasta, f))
        self.passos = os.path.join(pasta, 'passos.txt')
        # stdbuf: o simulador lê a entrada uma letra por vez e escreve na hora, como a serial da placa.
        # taskset: o simulador roda a placa em duas linhas de execução (o programa e as interrupções). Na
        # placa de verdade só existe um processador e a interrupção para o programa; em dois núcleos as duas
        # partes correm juntas e o motor do simulador às vezes trava no meio do movimento. Num núcleo só,
        # ele se comporta como a placa.
        global NUCLEO
        with TRAVA:
            nucleo = NUCLEO % (os.cpu_count() or 1)
            NUCLEO += 1
        fixar = ['taskset', '-c', str(nucleo)] if os.environ.get('FILUNA_FIXAR', '1' if PLACA == 'grbl' else '0') == '1' else []
        self.p = subprocess.Popen(fixar + ['stdbuf', '-i0', '-o0', SIM, '-n', '-t', str(vel), '-r', '0.002', '-s', self.passos, '-b', os.devnull],
                                  cwd=pasta, stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)
        self.log = open(os.path.join(pasta, 'conversa.txt'), 'wb')
        time.sleep(1.5)  # o simulador espera 1 s antes de ler a entrada
        self._ler_tudo(1.0)
        # Ajustes da máquina, gravados na "EEPROM" como o fabricante faz.
        for k, v in ajustes.items():
            self.p.stdin.write(f'{k}={v}\n'.encode())
            time.sleep(0.03)
        resp = self._ler_tudo(1.5)
        self.ajustes_recusados = resp.count(b'error')
        self.fim = False
        if caminho == 'usb':
            self.mestre, escravo = pty.openpty()
            tty.setraw(escravo)
            self.endereco = 'usb:' + os.ttyname(escravo)
            self._escravo = escravo
            threading.Thread(target=self._ponte_pty, daemon=True).start()
        else:
            self.srv = socket.socket()
            self.srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            porta = random.randint(20000, 40000)
            self.srv.bind(('127.0.0.1', porta))
            self.srv.listen(1)
            self.endereco = f'wifi:127.0.0.1:{porta}'
            threading.Thread(target=self._ponte_tcp, daemon=True).start()

    def _ler_tudo(self, espera):
        dados = b''
        fim = time.time() + espera
        while time.time() < fim:
            r, _, _ = select.select([self.p.stdout], [], [], 0.05)
            if r:
                b = os.read(self.p.stdout.fileno(), 4096)
                if not b:
                    break
                dados += b
        self.log.write(dados)
        return dados

    def _repassar(self, ler_cli, escrever_cli, fd_cli):
        while not self.fim:
            r, _, _ = select.select([fd_cli, self.p.stdout], [], [], 0.05)
            if fd_cli in r:
                try:
                    b = ler_cli()
                except OSError:
                    b = b''
                if not b:
                    break
                self.log.write(b'> ' + b + b'\n')
                self.p.stdin.write(b)
            if self.p.stdout in r:
                b = os.read(self.p.stdout.fileno(), 4096)
                if not b:
                    break
                self.log.write(b)
                try:
                    escrever_cli(b)
                except OSError:
                    break

    def _ponte_pty(self):
        self._repassar(lambda: os.read(self.mestre, 4096), lambda b: os.write(self.mestre, b), self.mestre)

    def _ponte_tcp(self):
        c, _ = self.srv.accept()
        self._repassar(lambda: c.recv(4096), c.sendall, c)

    def desligar(self):
        self.fim = True
        time.sleep(0.2)
        try:
            self.p.stdin.write(b'\x06')  # Ctrl-F: o simulador fecha limpo
            self.p.wait(timeout=5)
        except Exception:
            self.p.kill()
        self.log.close()


def queimado_mm(passos_arq, spm):
    """Comprimento percorrido com o PWM do laser ligado, segundo os passos que o firmware deu.
    None quando o simulador não mostra o PWM (nenhuma linha com PWM ligado)."""
    tot = 0.0
    ant = None
    viu_pwm = False
    for l in open(passos_arq, errors='replace'):
        if l.startswith('#'):
            continue
        m = re.match(r'\s*([\d.]+)\s+(-?\d+),\s*(-?\d+),\s*(-?\d+),\s*(\d+)', l)
        if not m:
            continue
        x, y, pwm = int(m.group(2)) / spm[0], int(m.group(3)) / spm[1], int(m.group(5))
        viu_pwm |= pwm > 0
        if ant and pwm > 0:
            tot += math.hypot(x - ant[0], y - ant[1])
        ant = (x, y)
    return round(tot, 1) if viu_pwm else None


def rodar(pid, caminho, ajustes, modo):
    pasta = os.path.join(SAIDA, f'{pid}-{caminho}-{modo}')
    placa = Placa(pasta, ajustes, caminho)
    cmd = [CAM, 'enviar', os.path.join(TRAB, pid + '.gcode'), '--maquina', pid, '--perfis', PERFIS,
           '--conexao', placa.endereco, '--json', '--controle']
    if modo == 'ensaio':
        cmd.append('--ensaio')
    env = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    res, pausas, parou, inicio = None, 0, False, time.time()
    for l in env.stdout:
        ev = json.loads(l)
        t = ev.get('evento')
        if t in ('pausa', 'pausado'):
            pausas += t == 'pausa'
            env.stdin.write('continuar\n')
            env.stdin.flush()
        elif t == 'progresso' and modo == 'parar' and not parou and ev['linha'] >= ev['total'] / 2:
            env.stdin.write('parar\n')
            env.stdin.flush()
            parou = True
        elif t == 'resultado':
            res = ev['resultado']
    env.wait(timeout=60)
    time.sleep(0.5)
    placa.desligar()
    spm = (float(ajustes.get('$100', 80)), float(ajustes.get('$101', 80)))
    q = queimado_mm(placa.passos, spm)
    return {'caminho': caminho, 'modo': modo, 'codigo': res and res['codigo'], 'ok': bool(res and res['ok']),
            'mensagem': res and res['mensagem'], 'linhas': res and res['linhas_confirmadas'],
            'total_linhas': res and res['total_linhas'], 'boas_vindas': res and res['maquina'].get('boas_vindas'),
            'versao': res and res['maquina'].get('versao'), 'ensaio': res and res.get('ensaio'),
            'queimado_mm': q, 'pausas': pausas, 'segundos_reais': round(time.time() - inicio, 1),
            'ajustes_recusados': placa.ajustes_recusados}


def tarefa(pid, saida_lista):
    p = perfil(pid)
    dial = p.get('controlador', {}).get('dialeto', 'grbl')
    if dial != PLACA:
        saida_lista.append({'id': pid, 'nome': p.get('nome', pid), 'dialeto': dial, 'pulado': True})
        return
    env_prev = json.load(open(os.path.join(TRAB, pid + '-envio.json')))
    esperado = env_prev['maquina_virtual']['comprimento_trabalho_mm'] if 'laser' in p else None
    # Ajustes da placa: os mesmos que a máquina virtual responde para este perfil. Sem fins de curso no
    # simulador, o "achar o zero" ($22) fica desligado e o zero é onde a cabeça está.
    aj = {k: v for k, v in env_prev['maquina']['ajustes'].items() if k not in ('$22', '$21', '$20')}
    aj['$22'] = 0
    # O simulador oficial é a placa antiga (Arduino de 16 MHz). Ela só dá uns 30 mil passos por segundo;
    # acima disso o motor para no meio do movimento (vimos no teste: a Falcon2 pede 50 000 mm/min com 80
    # passos/mm, uns 67 mil passos por segundo). A placa de verdade dessas máquinas é mais rápida, então
    # aqui a velocidade máxima de cada eixo fica limitada a 20 mil passos por segundo, só neste teste.
    limitados = {}
    for eixo in '012':
        mx, spm = f'$11{eixo}', float(aj.get(f'$10{eixo}', 80) or 80)
        teto = round(20000 * 60 / spm)
        if mx in aj and float(aj[mx]) > teto:
            limitados[mx] = (float(aj[mx]), teto)
            aj[mx] = teto
    caminhos = [c for c in (p.get('conexao', {}).get('tipos') or ['usb']) if c in ('usb', 'wifi')]
    item = {'id': pid, 'nome': p.get('nome', pid), 'tipo': 'laser' if 'laser' in p else 'cnc', 'dialeto': dial,
            'caminhos': caminhos, 'esperado_mm': esperado, 'rodadas': [],
            'velocidade_limitada': {k: {'perfil': a, 'teste': b} for k, (a, b) in limitados.items()}}
    item['rodadas'].append(rodar(pid, caminhos[0], aj, 'ensaio'))
    for c in caminhos:
        item['rodadas'].append(rodar(pid, c, aj, 'tudo'))
    item['rodadas'].append(rodar(pid, caminhos[0], aj, 'parar'))
    for r in item['rodadas']:
        if r['modo'] == 'ensaio':
            r['passou'] = r['ok'] and r['linhas'] == r['total_linhas'] and not r['queimado_mm']
        elif r['modo'] == 'parar':
            r['passou'] = r['codigo'] == 'parado' and r['linhas'] < r['total_linhas']
        else:
            r['passou'] = (r['ok'] and r['linhas'] == r['total_linhas'] and
                           (esperado is None or r['queimado_mm'] is None or
                            abs(r['queimado_mm'] - esperado) <= max(2.0, esperado * 0.01)))
    saida_lista.append(item)


ids = SO or sorted(f[:-6] for f in os.listdir(TRAB) if f.endswith('.gcode')
                   and os.path.exists(os.path.join(PERFIS, 'maquinas', f[:-6] + '.json')))
todos = []
fios = []
for pid in ids:
    t = threading.Thread(target=tarefa, args=(pid, todos))
    t.start()
    fios.append(t)
    while sum(f.is_alive() for f in fios) >= max(1, (os.cpu_count() or 4) // 2):
        time.sleep(0.5)
for t in fios:
    t.join()
todos.sort(key=lambda m: m['id'])
falhas = 0
for m in todos:
    if m.get('pulado'):
        print(f"--  {m['id']:28} {m['dialeto']}: o simulador de {FIRMWARE} não serve para esta placa")
        continue
    for r in m['rodadas']:
        falhas += not r['passou']
        print(f"{'ok ' if r['passou'] else 'FALHOU'} {m['id']:28} {r['caminho']:4} {r['modo']:6} {r['codigo']:8} "
              f"{r['linhas']}/{r['total_linhas']} queimado {r['queimado_mm']} mm (esperado {m['esperado_mm']}) "
              f"{r['segundos_reais']} s · {r['versao']}")
json.dump({'firmware': FIRMWARE, 'placa': PLACA, 'maquinas': todos, 'falhas': falhas},
          open(os.path.join(SAIDA, 'resultado.json'), 'w'), ensure_ascii=False, indent=1)
print(f"{sum(1 for m in todos if not m.get('pulado'))} máquinas no {FIRMWARE}, "
      f"{sum(len(m.get('rodadas', [])) for m in todos)} envios, {falhas} falha(s)")
sys.exit(1 if falhas else 0)
