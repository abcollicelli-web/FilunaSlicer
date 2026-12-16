"""Cenário simulado 'pular peça': fatia uma mesa com N peças separadas na Elegoo CC2 (Orca do servidor) e guarda o G-code."""
import json, subprocess, sys, time, shutil
from pathlib import Path
sys.path.insert(0, '/srv/filuna-v2/atual')
import trimesh
from app.fatiamento import motor, perfis, impressoras
N = int(sys.argv[1]) if len(sys.argv) > 1 else 6
ALT = float(sys.argv[2]) if len(sys.argv) > 2 else 20
ESC = float(sys.argv[3]) if len(sys.argv) > 3 else 1.0
P = Path('/root/trabalho/pular-peca'); T = P / 'tmp'; shutil.rmtree(T, ignore_errors=True); T.mkdir()
stls = []
for i in range(N):
    m = trimesh.creation.cylinder(radius=9*ESC, height=ALT, sections=48) if i % 2 else trimesh.creation.box((18*ESC, 18*ESC, ALT))
    f = P / 'stl' / f'peca{i+1}.stl'; m.export(f); stls.append(str(f))
imp = impressoras.POR_ID['elegoo-cc2']
maq = perfis.gravar(imp['fabricante'], imp['maquina'], T / 'maquina.json')
cfg = perfis.resolver(imp['fabricante'], imp['processo']); cfg.update(impressoras.EXTRA_PROCESSO); cfg['exclude_object'] = '1'
(T / 'processo.json').write_text(json.dumps(cfg))
fil = perfis.gravar(imp['fabricante'], imp['filamentos']['PLA'], T / 'fil.json')
(T / 'saida').mkdir(); casa = T / 'casa'; casa.mkdir()
t0 = time.time()
r = subprocess.run([motor.ORCA, '--datadir', str(casa / 'dados'), '--load-settings', f"{maq};{T/'processo.json'}", '--load-filaments', str(fil),
    '--arrange', '1', '--ensure-on-bed', '--slice', '0', '--export-statistics', '--outputdir', str(T / 'saida'), *stls],
    cwd=casa, env={'PATH': '/usr/bin:/bin', 'HOME': str(casa), 'LC_ALL': 'C'}, capture_output=True, text=True, timeout=600)
dt = time.time() - t0
g = T / 'saida' / 'plate_1.gcode'
print('orca rc', r.returncode, 'tempo de fatiar %.1fs' % dt, 'gcode', g.exists() and g.stat().st_size)
if g.exists(): shutil.copy(g, P / (f'mesa{N}.gcode' if ESC == 1 else f'mesa{N}g.gcode'))
else: print(r.stdout[-800:], r.stderr[-800:])
