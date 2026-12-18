# Gera docs/02-maquinas.md e docs/04b-resultados-por-maquina.md a partir do catálogo e de resultados/.
# Uso: python3 docs/gerar_tabelas.py motores-cnc-e-laser
import json, sys, os
R = sys.argv[1]  # motores-cnc-e-laser
cat = json.load(open(f'{R}/codigo/profiles/catalogo-maquinas.json'))
perfis = {os.path.splitext(f)[0] for f in os.listdir(f'{R}/codigo/profiles/maquinas')}
def fmt_area(a):
    if not a or a.get('x') is None: return '?'
    s = f"{a['x']:g} × {a['y']:g}"
    if a.get('z'): s += f" × {a['z']:g}"
    return s + ' mm'
def preco(p):
    if not p: return ''
    out = []
    if p.get('brl'): out.append(f"R$ {p['brl']:,.2f}".replace(',', 'X').replace('.', ',').replace('X', '.'))
    if p.get('eur'): out.append(f"€ {p['eur']:,.2f}".replace(',', 'X').replace('.', ',').replace('X', '.'))
    if p.get('usd'): out.append(f"US$ {p['usd']:,.2f}".replace(',', 'X').replace('.', ',').replace('X', '.'))
    return ' / '.join(out) or 'sem preço na página'
def con(c):
    s = []
    if c.get('usb'): s.append('USB')
    if c.get('wifi'): s.append('Wi-Fi')
    if c.get('cartao_sd'): s.append('cartão')
    if c.get('app_proprio'): s.append('app próprio')
    return ', '.join(s) or '?'
SUP = {'grbl_padrao': 'GRBL padrão (envio direto)', 'grblhal': 'grblHAL (envio direto)', 'fluidnc': 'FluidNC (envio direto)',
       'so_arquivo': 'só arquivo (.nc/.gcode)', 'fechado': 'fechado: só arquivo', 'smoothie': 'Smoothieware', 'ainda_nao': 'ainda não (jeito fechado)'}
L = ['# Catálogo de máquinas caseiras pesquisadas', '',
     f"Pesquisa feita em {cat['resumo']['data_pesquisa']} em páginas dos fabricantes, manuais, GitHub e fóruns (LightBurn, CNCzone e outros).",
     'Fonte completa, com links e o que foi deduzido (campo `inferido`): [`codigo/profiles/catalogo-maquinas.json`](../codigo/profiles/catalogo-maquinas.json).', '',
     'O preço é **só referência** do dia da pesquisa (loja e data estão no JSON). Ele não aparece na tela do Filuna.', '',
     '## Como essas máquinas se conectam', '']
for k, v in cat['resumo']['conexoes'].items():
    L.append(f"- **{ {'usb_serial':'Cabo USB','wifi':'Wi-Fi','cartao_sd':'Cartão de memória','apps':'Aplicativos dos fabricantes'}.get(k,k)}:** {v}")
L += ['', f"**Firmwares mais comuns:** {cat['resumo']['firmwares_dominantes']}", '']
if isinstance(cat['resumo'].get('proprietarios'), dict):
    L += ['**Máquinas com jeito fechado de conversar:**', '']
    for k, v in cat['resumo']['proprietarios'].items(): L.append(f'- **{k}:** {v}')
    L.append('')
for tipo, titulo in (('laser', 'Gravadoras a laser'), ('cnc', 'Fresadoras CNC')):
    ms = [m for m in cat['maquinas'] if (m['tipo'] == 'laser') == (tipo == 'laser')]
    L += [f'## {titulo} ({len(ms)})', '', '| Máquina | Área | Firmware | Conexão | Como o Filuna fala com ela | Perfil Filuna | Preço de referência |', '|---|---|---|---|---|---|---|']
    for m in ms:
        fw = (m.get('controlador') or {}).get('firmware') or '?'
        fw = fw.split(' (')[0]
        tem = '✅ `' + m['id'] + '`' if m['id'] in perfis else '—'
        L.append(f"| {m['fabricante']} {m['modelo']} | {fmt_area(m.get('area_mm'))} | {fw} | {con(m.get('conexao') or {})} | {SUP.get(m.get('suporte_filuna'), m.get('suporte_filuna') or '?')} | {tem} | {preco(m.get('preco_aprox'))} |")
    L.append('')
L += ['## Perfis genéricos (sem marca)', '', 'Além das 10 máquinas com perfil próprio, há 6 perfis genéricos para testar todos os firmwares: laser de diodo 10 W, laser de diodo 20 W com ar, laser de diodo 5 W com Marlin, laser CO₂ 40 W, CNC 3018 com grblHAL e CNC 6040 com tupia e FluidNC.', '']
open(f'{R}/docs/02-maquinas.md', 'w').write('\n'.join(L))

# ---------- testes ----------
res = {
 'virtual': json.load(open(f'{R}/resultados/maquina-virtual-filuna.json')),
 'grbl': json.load(open(f'{R}/resultados/firmware-oficial-grbl-1.1h.json')),
 'hal1': json.load(open(f'{R}/resultados/firmware-oficial-grblhal-ortur.json')),
 'hal2': json.load(open(f'{R}/resultados/firmware-oficial-grblhal-cnc3018.json')),
}
def mm(v):
    return 'não medido' if v is None else f'{v:,.1f} mm'.replace(',', 'X').replace('.', ',').replace('X', '.')
CAM = {'usb': 'cabo', 'wifi': 'Wi-Fi'}
MOD = {'ensaio': 'ensaio (só confere)', 'tudo': 'trabalho inteiro', 'parar': 'parar no meio'}
def modo(r):
    if 'modo' in r: return r['modo']
    return 'ensaio' if r.get('ensaio') else ('parar' if r.get('parar') else 'tudo')
def tabela(d, campo_mm):
    T = ['| Máquina | Tipo | Firmware | Caminho | Teste | Resultado | Linhas | Feito |', '|---|---|---|---|---|---|---|---|']
    n = 0; f = 0
    for m in d['maquinas']:
        for r in m.get('rodadas', []):
            n += 1; f += 0 if r.get('passou') else 1
            T.append(f"| {m.get('nome', m['id'])} | {m.get('tipo','')} | {m.get('dialeto','')} | {CAM.get(r['caminho'], r['caminho'])} | {MOD.get(modo(r), modo(r))} | {'✅ ' if r.get('passou') else '❌ '}{r.get('codigo')} | {r.get('linhas')}/{r.get('total_linhas')} | {mm(r.get(campo_mm))} |")
        if not m.get('rodadas'):
            T.append(f"| {m.get('nome', m['id'])} | {m.get('tipo','')} | {m.get('dialeto','')} | — | outro firmware: fica fora desta rodada | não se aplica | — | — |")
    return T, n, f
L = ['# Resultados dos testes simulados, máquina por máquina', '',
     'Gerado a partir dos arquivos em [`../resultados`](../resultados). Explicação do método em [04-testes-simulados.md](04-testes-simulados.md).', '',
     '"Feito" é o comprimento que o laser queimou (ou que a fresa andou cortando, na máquina virtual). No ensaio a placa só confere, então o certo é 0.', '']
for chave, titulo, campo in (('virtual', 'Máquina virtual do Filuna (todas as 16 máquinas)', 'feito_mm'),
                             ('grbl', 'Firmware oficial GRBL 1.1h (grbl-sim), rodado no servidor da Filuna', 'queimado_mm'),
                             ('hal1', 'Firmware oficial grblHAL (grblHAL Simulator): Ortur Laser Master 3', 'queimado_mm'),
                             ('hal2', 'Firmware oficial grblHAL (grblHAL Simulator): CNC 3018', 'queimado_mm')):
    T, n, f = tabela(res[chave], campo)
    L += [f'## {titulo}', '', f'**{n} envios, {f} falha(s).**', ''] + T + ['']
open(f'{R}/docs/04b-resultados-por-maquina.md', 'w').write('\n'.join(L))
print('ok')
