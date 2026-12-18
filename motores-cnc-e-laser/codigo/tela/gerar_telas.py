#!/usr/bin/env python3
"""Filuna CAM - gera os esboços da tela "Laser e CNC" (HTML no padrão Visual C) com dados de verdade.

Os números vêm de um envio de verdade para a máquina virtual do Filuna CAM e do catálogo de máquinas pesquisado.
Isto é só esboço para aprovação: não está ligado ao programa.

Uso: gerar_telas.py <pasta-de-saída> <vista.svg> <relatorio-envio.json> <evento-progresso.json>
                      [<resultado da máquina virtual.json> [<resultado do firmware oficial.json> ...]]

Os dois últimos são opcionais: com eles sai também a tela 3, "Testes simulados"
(tests/maquinas_simuladas.py e tests/simulador_oficial.py).
"""
import html
import json
import os
import sys

AQUI = os.path.dirname(os.path.abspath(__file__))
PERFIS = os.path.join(AQUI, '..', 'profiles')

saida, vista_svg, rel_path, prog_path = sys.argv[1:5]
sim_path = sys.argv[5] if len(sys.argv) > 5 else None
oficial_paths = sys.argv[6:]
rel = json.load(open(rel_path))
prog = json.load(open(prog_path))
cat = json.load(open(os.path.join(PERFIS, 'catalogo-maquinas.json')))
perfis = {f[:-5] for f in os.listdir(os.path.join(PERFIS, 'maquinas')) if f.endswith('.json')}
vista = open(vista_svg).read()
e = html.escape


def num(v, casas=0):
    s = f'{v:,.{casas}f}'
    return s.replace(',', 'X').replace('.', ',').replace('X', '.')


CSS = """
@page{size:1440px 960px;margin:0}
:root{--magenta:#FF2E8A;--magenta-deep:#C2185B;--orange:#FF6B1A;--violeta:#7B4BFF;--bg:#EDEBE7;--fundo:#F8F6F3;
--panel:#FFFFFF;--side:#FCFAF7;--line:#ECE8E2;--muted:#9A948C;--ink:#2C2A28;--ink2:#6B6660;--pill:#F1EEE9;--rose:#FDE3EC;
--good:#1f8f5f;--good-bg:#E3F5EC;--warn:#D9480F;--warn-bg:#FFF0E6;--scene:#1B1F22}
*{box-sizing:border-box;margin:0;padding:0}
body{background:var(--bg);font-family:'Inter',sans-serif;color:var(--ink);font-size:14px;width:1440px;height:960px;
 padding:22px 30px 0}
.moldura{display:flex;justify-content:space-between;font-size:11px;letter-spacing:.14em;font-weight:700;text-transform:uppercase;
 color:var(--ink);margin-bottom:16px}
.moldura span:last-child{color:var(--ink2);font-weight:600}
.app{background:var(--fundo);border-radius:18px;box-shadow:0 18px 40px rgba(60,50,40,.08);overflow:hidden;height:812px;
 display:flex;flex-direction:column}
.topo{display:flex;align-items:center;height:58px;padding:0 14px;border-bottom:1px solid var(--line);background:#FCFAF7}
.logo{font-weight:900;font-size:24px;letter-spacing:-.03em;color:var(--magenta);padding:4px 10px;border-radius:10px;background:#FFF1F6}
.logo b{color:var(--orange);font-size:17px;margin-left:2px}
.sep{width:1px;height:26px;background:var(--line);margin:0 14px}
.aba{padding:8px 8px;border-radius:10px;font-size:13px;color:var(--ink2);margin-right:4px}
.aba.on{background:var(--rose);color:var(--magenta-deep);font-weight:700}
.aba.nova{position:relative}
.aba .novo{font-size:9.5px;font-weight:800;letter-spacing:.06em;background:var(--magenta);color:#fff;border-radius:6px;padding:1px 5px;
 margin-left:6px;vertical-align:2px}
.dir{margin-left:auto;display:flex;align-items:center;gap:8px;padding-right:6px}
.btn{white-space:nowrap;display:inline-flex;align-items:center;gap:8px;height:36px;padding:0 15px;border-radius:10px;font-size:13.5px;font-weight:650;
 border:1px solid var(--line);background:#fff;color:var(--ink)}
.btn.primario{background:var(--magenta-deep);color:#fff;border-color:var(--magenta-deep)}
.btn.parar{color:var(--warn);border-color:#F3C9B3}
.btn.apagado{opacity:.45}
.btn.largo{flex:1;justify-content:center;height:40px}
svg.ic{width:17px;height:17px;fill:none;stroke:currentColor;stroke-width:1.7;stroke-linecap:round;stroke-linejoin:round}
.redondo{width:32px;height:32px;border-radius:50%;border:1px solid var(--line);display:flex;align-items:center;justify-content:center;
 color:var(--ink2);background:#fff}
.corpo{display:flex;flex:1;min-height:0}
.lado{width:300px;flex:none;border-right:1px solid var(--line);background:var(--side);padding:18px 18px}
.lbl{font-size:10.5px;letter-spacing:.13em;text-transform:uppercase;color:var(--muted);font-weight:700}
.campo{margin:8px 0 12px}
.campo .t{font-size:12px;color:var(--ink2);margin-bottom:5px}
.sel{border:1px solid #E3D8CC;border-radius:9px;background:#fff;height:36px;padding:0 11px;display:flex;align-items:center;
 justify-content:space-between;font-size:13.5px}
.sel:after{content:"";width:6px;height:6px;border-right:1.6px solid var(--ink2);border-bottom:1.6px solid var(--ink2);
 transform:rotate(45deg);margin-top:-4px}
.seg{display:flex;background:var(--pill);border-radius:10px;padding:3px;gap:3px}
.seg div{flex:1;text-align:center;font-size:12.5px;padding:7px 0;border-radius:8px;color:var(--ink2)}
.seg div.on{background:#fff;color:var(--magenta-deep);font-weight:700;box-shadow:0 1px 2px rgba(0,0,0,.06)}
.h2{font-size:17px;font-weight:750;margin:16px 0 8px}
.camada{display:flex;align-items:center;gap:9px;padding:7px 0;border-bottom:1px solid var(--line);font-size:13px}
.camada:last-child{border-bottom:none}
.camada .cor{width:11px;height:11px;border-radius:3px;flex:none}
.camada .nome{font-weight:650;width:62px}
.camada .v{color:var(--ink2);font-size:12px}
.check{display:flex;gap:8px;font-size:12.5px;margin:6px 0;color:var(--ink)}
.check i{width:16px;height:16px;border-radius:50%;background:var(--good-bg);color:var(--good);font-style:normal;font-size:10px;
 display:flex;align-items:center;justify-content:center;flex:none;font-weight:900;margin-top:1px}
.check small{display:block;color:var(--muted);font-size:11.5px}
.meio{flex:1;padding:18px 20px;display:flex;flex-direction:column;min-width:0}
.cab{display:flex;align-items:flex-end;justify-content:space-between;margin-bottom:14px}
.h1{white-space:nowrap;font-size:26px;font-weight:800;letter-spacing:-.02em;display:flex;align-items:center;gap:12px}
.sub{color:var(--ink2);font-size:13.5px;margin-top:4px}
.pill{white-space:nowrap;font-size:11.5px;font-weight:700;padding:4px 11px;border-radius:20px;background:var(--pill);color:var(--ink2)}
.pill.ok{background:var(--good-bg);color:var(--good)}.pill.alerta{background:var(--warn-bg);color:var(--warn)}
.pill.rosa{background:var(--rose);color:var(--magenta-deep)}.pill.roxo{background:#EEE8FF;color:#5B34D6}
.info{white-space:nowrap;display:flex;align-items:center;gap:7px;font-size:13px;color:var(--ink)}
.cena{flex:1;background:var(--scene);border-radius:16px;position:relative;overflow:hidden}
.cena .chip{position:absolute;left:16px;top:14px;font-size:12px;color:#E8E4DE;background:rgba(255,255,255,.07);
 border:1px solid rgba(255,255,255,.12);border-radius:9px;padding:6px 11px;white-space:nowrap;display:flex;align-items:center;gap:8px}
.cena .desenho{position:absolute;left:50%;top:48%;transform:translate(-50%,-50%)}
.cena .rodape{position:absolute;left:20px;right:34px;bottom:16px;display:flex;justify-content:space-between;align-items:flex-end}
.cena .lbl{color:#8E9AA3}
.cena .grande{color:#fff;font-size:19px;font-weight:600;margin-top:4px}
.leg{display:flex;gap:16px;font-size:12px;color:#C9C4BD}
.leg span{white-space:nowrap;display:flex;align-items:center;gap:6px}
.leg i{width:14px;height:3px;border-radius:2px;display:inline-block}
.direita{width:360px;flex:none;padding:18px 22px 18px 6px;display:flex;flex-direction:column}
.titulo{font-size:22px;font-weight:800;letter-spacing:-.02em;margin-top:6px}
.arq{color:var(--ink2);font-size:12.5px;margin-top:2px}
.numeros{display:flex;align-items:flex-end;justify-content:space-between;margin:14px 0 10px}
.pct{font-size:62px;font-weight:700;letter-spacing:-.04em;line-height:.9}
.pct small{font-size:22px;font-weight:500;color:var(--ink2);margin-left:4px}
.rest{font-size:20px;font-weight:600;text-align:right}
.rest small{display:block;font-size:12px;color:var(--ink2);font-weight:400}
.bar{height:6px;border-radius:6px;background:#E6E0D8;overflow:hidden}.bar i{display:block;height:100%;background:var(--magenta-deep)}
.barinfo{display:flex;justify-content:space-between;font-size:12px;color:var(--ink2);margin-top:7px}
.passos{display:flex;justify-content:space-between;margin:16px 0 4px;position:relative}
.passos:before{content:"";position:absolute;left:5px;right:5px;top:4px;height:1px;background:#DCD5CC}
.passo{font-size:11px;color:var(--ink2);position:relative;padding-top:15px}
.passo:before{content:"";position:absolute;left:0;top:0;width:9px;height:9px;border-radius:50%;background:#CFC8BF}
.passo.on:before{background:var(--magenta-deep)}.passo.on{color:var(--ink);font-weight:600}
.linhafina{height:1px;background:var(--line);margin:14px 0}
.dupla{display:flex;gap:18px}.dupla>div{flex:1}
.valor{font-size:26px;font-weight:650;letter-spacing:-.02em;margin-top:4px}
.valor small{font-size:13px;font-weight:500;color:var(--ink2);margin-left:3px}
.pequeno{font-size:11.5px;color:var(--ink2);margin-top:2px}
.ctl{font-size:15px;font-weight:750}
.botoes{display:flex;gap:10px;margin:10px 0 8px}
.log{font-size:11.5px;color:var(--ink2);line-height:1.65}
.log b{color:var(--ink);font-weight:600}
.base{height:34px;border-top:1px solid var(--line);display:flex;align-items:center;padding:0 20px;font-size:12px;color:var(--ink2);gap:26px;
 background:#FCFAF7}
.base .on{color:var(--magenta-deep);font-weight:700}
.base .fim{margin-left:auto}
.legenda{display:flex;justify-content:space-between;margin-top:14px;font-size:13px;color:var(--ink)}
.legenda span:last-child{color:var(--ink2);font-size:12px}
.legenda2{font-size:12px;color:var(--ink2);margin-top:6px}
/* lista de máquinas */
.filtro{display:flex;justify-content:space-between;align-items:center;padding:8px 10px;border-radius:9px;font-size:13.5px;margin:2px 0}
.filtro.on{background:var(--rose);color:var(--magenta-deep);font-weight:700}
.filtro span{font-size:12px;color:var(--muted);font-weight:600}
.grade{display:grid;grid-template-columns:1fr 1fr 1fr;gap:12px}
.cartao{background:#fff;border:1px solid var(--line);border-radius:14px;padding:13px 14px;height:142px;position:relative}
.cartao.escolhida{border:2px solid var(--magenta-deep);padding:12px 13px}
.cartao .fab{font-size:10.5px;letter-spacing:.12em;text-transform:uppercase;color:var(--muted);font-weight:700}
.cartao .mod{white-space:nowrap;overflow:hidden;font-size:15px;font-weight:750;margin-top:3px;letter-spacing:-.01em}
.cartao .det{font-size:12px;color:var(--ink2);margin-top:3px}
.cartao .tags{display:flex;gap:5px;margin-top:9px;flex-wrap:wrap}
.tag{font-size:11px;font-weight:600;border:1px solid var(--line);border-radius:7px;padding:2px 7px;color:var(--ink2)}
.cartao .st{position:absolute;left:14px;bottom:12px}
.cartao .teste{position:absolute;right:14px;bottom:15px;font-size:11.5px;font-weight:650;color:var(--good)}
/* testes simulados */
.tabela{background:#fff;border:1px solid var(--line);border-radius:14px;overflow:hidden}
.tabela .ln{display:grid;grid-template-columns:236px 66px 128px 80px minmax(0,1.75fr) minmax(0,1fr) minmax(0,1.08fr);align-items:center;gap:10px;
 padding:0 14px;height:34px;border-bottom:1px solid var(--line);font-size:12.5px}
.tabela .ln:last-child{border-bottom:none}
.tabela .ln.cab{height:34px;background:#FCFAF7;font-size:10px;letter-spacing:.1em;text-transform:uppercase;color:var(--muted);font-weight:700}
.tabela .ln.escolhida{background:#FFF7FA}
.tabela .nm{max-width:236px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;font-weight:700;font-size:13px}
.tabela .nm small{display:block;font-size:10px;letter-spacing:.1em;text-transform:uppercase;color:var(--muted);font-weight:700;margin-bottom:-1px}
.tabela .cel{white-space:nowrap;overflow:hidden;display:flex;align-items:center;gap:6px;color:var(--ink2);font-size:11.5px}
.tabela .pill{font-size:11px;padding:3px 9px}
.resumo{display:flex;gap:12px;margin:8px 0 14px}
.resumo>div{flex:1;background:#fff;border:1px solid var(--line);border-radius:12px;padding:10px 12px}
.resumo .valor{font-size:24px}
.busca{border:1px solid #E3D8CC;border-radius:10px;height:38px;display:flex;align-items:center;gap:9px;padding:0 12px;color:var(--muted);
 font-size:13.5px;background:#fff;width:360px}
"""

I = {
    'sino': '<path d="M6 8a6 6 0 1 1 12 0c0 7 3 8 3 8H3s3-1 3-8"/><path d="M10 20a2 2 0 0 0 4 0"/>',
    'ajuda': '<circle cx="12" cy="12" r="9"/><path d="M9.5 9a2.5 2.5 0 1 1 3.5 2.3c-.6.3-1 .8-1 1.5V14"/><path d="M12 17h0"/>',
    'engr': '<circle cx="12" cy="12" r="3"/><path d="M19.4 15a1.7 1.7 0 0 0 .3 1.8l.1.1a2 2 0 1 1-2.8 2.8l-.1-.1a1.7 1.7 0 0 0-1.8-.3 1.7 1.7 0 0 0-1 1.5V21a2 2 0 1 1-4 0v-.1a1.7 1.7 0 0 0-1.1-1.5 1.7 1.7 0 0 0-1.8.3l-.1.1a2 2 0 1 1-2.8-2.8l.1-.1a1.7 1.7 0 0 0 .3-1.8 1.7 1.7 0 0 0-1.5-1H3a2 2 0 1 1 0-4h.1a1.7 1.7 0 0 0 1.5-1.1 1.7 1.7 0 0 0-.3-1.8l-.1-.1a2 2 0 1 1 2.8-2.8l.1.1a1.7 1.7 0 0 0 1.8.3H9a1.7 1.7 0 0 0 1-1.5V3a2 2 0 1 1 4 0v.1a1.7 1.7 0 0 0 1 1.5 1.7 1.7 0 0 0 1.8-.3l.1-.1a2 2 0 1 1 2.8 2.8l-.1.1a1.7 1.7 0 0 0-.3 1.8V9a1.7 1.7 0 0 0 1.5 1H21a2 2 0 1 1 0 4h-.1a1.7 1.7 0 0 0-1.5 1z"/>',
    'baixar': '<path d="M12 3v12"/><path d="m7 10 5 5 5-5"/><path d="M5 21h14"/>',
    'enviar': '<path d="M12 21V9"/><path d="m7 14 5-5 5 5"/><path d="M5 3h14"/>',
    'wifi': '<path d="M5 12.5a10 10 0 0 1 14 0"/><path d="M8.5 16a5 5 0 0 1 7 0"/><path d="M2 9a15 15 0 0 1 20 0"/><path d="M12 19.5h0"/>',
    'chip': '<rect x="6" y="6" width="12" height="12" rx="2"/><path d="M9 2v4M15 2v4M9 18v4M15 18v4M2 9h4M2 15h4M18 9h4M18 15h4"/>',
    'escudo': '<path d="M12 22s8-4 8-10V5l-8-3-8 3v7c0 6 8 10 8 10z"/><path d="m9 12 2 2 4-4"/>',
    'relogio': '<circle cx="12" cy="12" r="9"/><path d="M12 7v5l3 2"/>',
    'pausa': '<path d="M9 5v14M15 5v14"/>',
    'parar': '<rect x="6" y="6" width="12" height="12" rx="1.5"/>',
    'tela': '<rect x="3" y="5" width="18" height="12" rx="2"/><path d="M8 21h8M12 17v4"/>',
    'lupa': '<circle cx="11" cy="11" r="7"/><path d="m20 20-3.5-3.5"/>',
    'mais': '<path d="M12 5v14M5 12h14"/>',
}


def ic(n, cor='#6B6660'):
    # Cores escritas no próprio desenho: o gerador de imagem não aplica o CSS dentro do SVG.
    return (f'<svg class="ic" viewBox="0 0 24 24" width="17" height="17" fill="none" stroke="{cor}" stroke-width="1.7" '
            f'stroke-linecap="round" stroke-linejoin="round">{I[n]}</svg>')


def topo(direita):
    abas = ['Início', 'Preparação', 'Visualização', 'Dispositivo', 'Laser e CNC', 'Projeto', 'Calibração']
    h = ''.join(f'<div class="aba on nova">{a}<span class="novo">NOVO</span></div>' if a == 'Laser e CNC'
                else f'<div class="aba">{a}</div>' for a in abas)
    return (f'<div class="topo"><div class="logo">Filuna<b>3D</b></div><div class="sep"></div>{h}'
            f'<div class="dir"><div class="redondo">{ic("sino")}</div><div class="redondo">{ic("ajuda")}</div>'
            f'{direita}<div style="width:18px;flex:none"></div></div></div>')


def pagina(titulo_moldura, corpo, legenda, legenda_dir, legenda2):
    return (f'<!doctype html><html lang="pt-BR"><head><meta charset="utf-8"><title>Filuna · {e(titulo_moldura)}</title>'
            f'<style>{CSS}</style></head><body>'
            f'<div class="moldura"><span>Filuna / Laser e CNC</span><span>Esboço para aprovação · 18 dez 2026</span></div>'
            f'<div class="app">{corpo}</div>'
            f'<div class="legenda"><span>{legenda}</span><span>{legenda_dir}</span></div>'
            f'<div class="legenda2">{legenda2}</div></body></html>')


# ---------------- Tela 1: enviando para a máquina ----------------
maq = rel['maquina']
aj = maq['ajustes']
mv = rel.get('maquina_virtual', {})
perfil = json.load(open(os.path.join(PERFIS, 'maquinas', 'creality-falcon2-22w.json')))
plano = json.load(open(os.path.join(os.path.dirname(rel_path), 'creality-falcon2-22w-plano.json')))
tot_s = 127.0  # tempo do trabalho inteiro na máquina virtual (envio completo, relatório da matriz)
pct = prog['pct']
lim = plano['limites_mm']
larg, alt = lim['x_max'] - lim['x_min'], lim['y_max'] - lim['y_min']
rest = round(tot_s * (1 - pct / 100))
cores = {'Gravar': '#2B59FF', 'Marcar': '#16A34A', 'Cortar': '#E11D48'}
camadas = ''.join(
    f'<div class="camada"><span class="cor" style="background:{cores.get(c["nome"], "#999")}"></span>'
    f'<span class="nome">{e(c["nome"])}</span><span class="v">{num(c["potencia_pct"])}% · {num(c["velocidade_mm_min"])} mm/min'
    f'{" · " + str(c["passadas"]) + "×" if c["passadas"] > 1 else ""}</span></div>'
    for c in plano['camadas'])
vista_in = vista.replace('<svg ', '<svg style="width:640px;height:354px" ', 1)

lado = f"""
<div class="lado">
 <div class="lbl">Máquina</div>
 <div class="campo"><div class="sel">Creality Falcon2 22W</div></div>
 <div class="campo"><div class="t">Como está ligada</div>
  <div class="seg"><div>Cabo USB</div><div>Wi-Fi</div><div class="on">Virtual</div></div></div>
 <div class="pequeno" style="margin-top:-4px">Máquina virtual do Filuna: responde igual a uma GRBL de verdade, sem laser.</div>
 <div class="h2">Trabalho</div>
 <div class="campo"><div class="t">Desenho</div><div class="sel">Chaveiro Filuna · {num(larg)} × {num(alt)} mm</div></div>
 <div class="campo" style="margin-bottom:6px"><div class="t">Camadas (cor do desenho)</div></div>
 {camadas}
 <div class="h2">Antes de enviar</div>
 <div class="check"><i>✓</i><div>Modo laser ligado<small>A máquina respondeu $32={int(aj['$32'])}</small></div></div>
 <div class="check"><i>✓</i><div>Cabe na mesa<small>{num(larg)} × {num(alt)} mm de {num(aj['$130'])} × {num(aj['$131'])} mm</small></div></div>
 <div class="check"><i>✓</i><div>Zero achado nos fins de curso<small>A máquina pede isso ao ligar ($22=1)</small></div></div>
 <div class="check"><i>✓</i><div>Potência na escala certa<small>Máximo da máquina S{int(aj['$30'])}, igual ao perfil</small></div></div>
</div>"""

meio = f"""
<div class="meio">
 <div class="cab">
  <div><div class="lbl">Laser e CNC</div>
   <div class="h1">Creality Falcon2 22W <span class="pill rosa">Gravando</span></div>
   <div class="sub">Laser de diodo 22 W · {e(maq['boas_vindas'].split(' [')[0])} · mesa {num(aj['$130'])} × {num(aj['$131'])} mm</div></div>
  <div style="display:flex;gap:22px;align-items:center">
   <div class="info">{ic('escudo', '#1f8f5f')} Conferida antes de começar</div>
  </div>
 </div>
 <div class="cena">
  <div class="chip">{ic('tela', '#C9C4BD')} Máquina virtual · não é a máquina real</div>
  <div class="desenho">{vista_in}</div>
  <div class="rodape">
   <div><div class="lbl">Vista do trabalho</div><div class="grande">Linha {num(prog['linha'])} de {num(prog['total'])}</div></div>
   <div class="leg"><span><i style="background:#FF6B1A"></i>Já feito</span><span><i style="background:#5b6166"></i>Falta</span></div>
  </div>
 </div>
</div>"""

direita = f"""
<div class="direita">
 <div class="lbl">Trabalho atual</div>
 <div class="titulo">Chaveiro Filuna</div>
 <div class="arq">chaveiro-filuna.gcode · {num(prog['total'])} linhas</div>
 <div class="numeros"><div class="pct">{num(pct)}<small>%</small></div>
  <div class="rest">{rest} s<small>restante</small></div></div>
 <div class="bar"><i style="width:{pct}%"></i></div>
 <div class="barinfo"><span>Gravar · {num(prog['velocidade_mm_min'])} mm/min</span><span>{int(tot_s // 60)} min {int(tot_s % 60):02d} s total</span></div>
 <div class="passos"><div class="passo on">Ligada</div><div class="passo on">Conferida</div><div class="passo on">Gravando</div><div class="passo">Pronto</div></div>
 <div class="linhafina"></div>
 <div class="dupla">
  <div><div class="lbl">Potência</div><div class="valor">{num(prog['s'] / aj['$30'] * 100)}<small>%</small></div><div class="pequeno">S{int(prog['s'])} de {int(aj['$30'])}</div></div>
  <div><div class="lbl">Cabeça em</div><div class="valor">{num(prog['x'], 1)}<small>, {num(prog['y'], 1)}</small></div><div class="pequeno">X e Y em mm</div></div>
 </div>
 <div class="linhafina"></div>
 <div class="ctl">Controle</div>
 <div class="botoes"><div class="btn largo">{ic('pausa')} Pausar</div><div class="btn largo parar">{ic('parar', '#D9480F')} Parar</div></div>
 <div class="pequeno">Parar desliga o laser na hora. Depois a máquina pede o zero de novo.</div>
 <div class="linhafina"></div>
 <div class="lbl" style="margin-bottom:6px">O que a máquina respondeu</div>
 <div class="log"><b>{e(maq['boas_vindas'].split(' [')[0])}</b> · memória de {maq['buffer_rx']} letras · {maq['blocos_planejador']} movimentos à frente<br>
 Zero achado ($H) · nenhum erro · nenhum aviso</div>
</div>"""

corpo1 = (topo(f'<div class="btn">{ic("baixar")} Salvar G-code</div><div class="btn primario apagado">{ic("enviar", '#ffffff')} Enviar</div>')
          + f'<div class="corpo">{lado}{meio}{direita}</div>'
          + '<div class="base"><span class="on">Enviar</span><span>Máquinas</span><span>Testes simulados</span>'
            '<span>Teste de material</span><span>Histórico</span>'
            '<span class="fim">O Filuna confere a máquina antes de ligar o laser.</span></div>')
open(os.path.join(saida, 'laser-cnc-enviando.html'), 'w').write(pagina(
    'Enviando', corpo1,
    '01 / Laser e CNC · enviando para a máquina',
    'Números de um envio de verdade para a máquina virtual do Filuna (parado em 63%)',
    'Esboço · não ligado ao programa · aguardando aprovação do Anderson'))

# ---------------- Tela 2: escolher a máquina ----------------
ms = cat['maquinas']


def status(m):
    s = m['suporte_filuna']
    if s == 'grbl_padrao' and m['id'] in perfis:
        return '<span class="pill ok">Pronta no Filuna</span>', 0
    if s == 'grbl_padrao':
        return '<span class="pill roxo">Deve funcionar (GRBL)</span>', 1
    if s == 'so_arquivo':
        return '<span class="pill alerta">Só por arquivo</span>', 2
    return '<span class="pill">Ainda não</span>', 3


# Resultado dos testes simulados (opcional): marca no cartão as máquinas que passaram em tudo.
sim = json.load(open(sim_path)) if sim_path else None
# Um ou mais resultados de firmware oficial (GRBL 1.1h, grblHAL): juntos numa lista só.
oficial = None
for _p in oficial_paths:
    _d = json.load(open(_p))
    for _m in _d['maquinas']:
        _m['firmware'] = _d['firmware']
    if oficial is None:
        oficial = {'maquinas': []}
    # Só conta a máquina no firmware que ela usa de verdade (uma Ortur grblHAL não vale no GRBL 1.1h).
    _placa = _d.get('placa', 'grbl')
    oficial['maquinas'] += [m for m in _d['maquinas'] if not m.get('pulado') and m.get('dialeto', _placa) == _placa]
sim_por_id = {m['id']: m for m in (sim or {}).get('maquinas', [])}
oficial_por_id = {m['id']: m for m in (oficial or {}).get('maquinas', [])}


def passou_tudo(pid):
    m = sim_por_id.get(pid)
    return bool(m) and all(r.get('passou') for r in m['rodadas'])


def marca_teste(m):
    return '✓ Teste simulado' if passou_tudo(m['id']) else ''


def tags(m):
    c = m.get('conexao') or {}
    t = []
    if c.get('usb'):
        t.append('Cabo USB')
    if c.get('wifi'):
        t.append('Wi-Fi')
    if c.get('cartao_sd'):
        t.append('Cartão')
    return ''.join(f'<span class="tag">{x}</span>' for x in t)


def detalhe(m):
    a = m.get('area_mm') or {}
    area = f'{num(a["x"])} × {num(a["y"])} mm' if a.get('x') and a.get('y') else 'área não conferida'
    if m['tipo'] == 'laser':
        w = m.get('potencia_optica_w')
        return f'Laser {m.get("fonte_laser") or ""} {str(w) + " W" if w else ""} · {area}'.replace('  ', ' ')
    return f'Fresadora CNC · {area}'


# Só máquinas de uso caseiro (o preço da pesquisa só serve para separar as profissionais; não aparece na tela).
def no_orcamento(m):
    p = m.get('preco_aprox') or {}
    return not ((p.get('brl') or 0) > 5500 or (p.get('eur') or 0) > 2200 or (p.get('usd') or 0) > 2400)


fora = [m for m in ms if not no_orcamento(m)]
ms = [m for m in ms if no_orcamento(m)]
lasers = [m for m in ms if m['tipo'] == 'laser']
cnc = [m for m in ms if m['tipo'] == 'cnc']
ordem = sorted(lasers, key=lambda m: status(m)[1])
cartoes = ''
for m in ordem[:12]:
    st, _ = status(m)
    esc = ' escolhida' if m['id'] == 'creality-falcon2-22w' else ''
    mod = m['modelo'].split(' (')[0]
    cartoes += (f'<div class="cartao{esc}"><div class="fab">{e(m["fabricante"])}</div><div class="mod">{e(mod)}</div>'
                f'<div class="det">{e(detalhe(m))}</div><div class="tags">{tags(m)}</div>'
                f'<div class="st">{st}</div><div class="teste">{marca_teste(m)}</div></div>')

cont = {k: 0 for k in range(4)}
for m in lasers:
    cont[status(m)[1]] += 1
lado2 = f"""
<div class="lado">
 <div class="lbl">Tipo</div>
 <div style="margin:8px 0 16px">
  <div class="filtro on">Laser<span>{len(lasers)}</span></div>
  <div class="filtro">Fresadora CNC<span>{len(cnc)}</span></div>
 </div>
 <div class="lbl">Como o Filuna conversa com ela</div>
 <div style="margin:8px 0 16px">
  <div class="filtro">Pronta no Filuna<span>{cont[0]}</span></div>
  <div class="filtro">Deve funcionar (GRBL)<span>{cont[1]}</span></div>
  <div class="filtro">Só por arquivo<span>{cont[2]}</span></div>
  <div class="filtro">Ainda não<span>{cont[3]}</span></div>
 </div>
 <div class="lbl">O que quer dizer</div>
 <div class="log" style="margin-top:8px">
  <b>Pronta no Filuna</b>: tem perfil e passou na máquina virtual.<br>
  <b>Deve funcionar</b>: usa GRBL, falta o perfil próprio.<br>
  <b>Só por arquivo</b>: o Filuna salva o arquivo e você leva no cartão ou no app da marca.<br>
  <b>Ainda não</b>: a marca usa um jeito fechado de conversar.
 </div>
 <div class="btn" style="margin-top:18px;width:100%;justify-content:center">{ic('mais')} Minha máquina não está aqui</div>
</div>"""

meio2 = f"""
<div class="meio" style="padding-right:24px">
 <div class="cab">
  <div><div class="lbl">Laser e CNC</div><div class="h1">Escolha sua máquina</div>
   <div class="sub">Máquinas de uso caseiro, pesquisadas em manuais, lojas, GitHub e fóruns.</div></div>
  <div class="busca">{ic('lupa')} Procurar marca ou modelo</div>
 </div>
 <div class="grade">{cartoes}</div>
</div>"""

corpo2 = (topo(f'<div class="btn">{ic("wifi")} Procurar na rede</div><div class="btn primario">Usar esta máquina</div>')
          + f'<div class="corpo">{lado2}{meio2}</div>'
          + '<div class="base"><span>Enviar</span><span class="on">Máquinas</span><span>Testes simulados</span>'
            '<span>Teste de material</span><span>Histórico</span>'
            f'<span class="fim">{len(ms) + len(fora)} máquinas pesquisadas · {len(fora)} de uso profissional ficam de fora</span></div>')
open(os.path.join(saida, 'laser-cnc-maquinas.html'), 'w').write(pagina(
    'Máquinas', corpo2,
    '02 / Laser e CNC · escolher a máquina',
    'Dados do catálogo pesquisado (profiles/catalogo-maquinas.json)',
    'Esboço · não ligado ao programa · aguardando aprovação do Anderson'))
# ---------------- Tela 3: testes simulados ----------------
NOMES_PROGRAMA = {'grbl': 'GRBL 1.1', 'grblhal': 'grblHAL', 'fluidnc': 'FluidNC', 'marlin': 'Marlin'}


def celula(pill, texto=''):
    return f'<div class="cel">{pill}<span>{texto}</span></div>'


def linha_teste(m):
    pid = m['id']
    perfil_m = json.load(open(os.path.join(PERFIS, 'maquinas', pid + '.json')))
    fab = perfil_m.get('fabricante') or 'genérico'
    fab = 'Genérico' if fab == 'genérico' else fab.split(' (')[0]
    mod = m['nome'].split(' (')[0]
    if fab != 'Genérico' and mod.lower().startswith(fab.lower() + ' '):
        mod = mod[len(fab) + 1:]  # a marca já aparece em cima
    prog_nome = NOMES_PROGRAMA.get(m['dialeto'], m['dialeto'])
    lig = ''.join(f'<span class="tag">{"Cabo USB" if c == "usb" else "Wi-Fi"}</span>' for c in m['caminhos'])
    rods = m['rodadas']
    ens = next((r for r in rods if r.get('ensaio')), None)
    tudo = [r for r in rods if not r.get('ensaio') and not r.get('parar')]
    par = next((r for r in rods if r.get('parar')), None)
    if ens is None:
        c_ens = celula('<span class="pill">Não rodou</span>')
    elif ens['codigo'] == 'sem_ensaio':
        c_ens = celula('<span class="pill alerta">Não existe</span>')
    elif ens.get('passou'):
        c_ens = celula('<span class="pill ok">Passou</span>')
    else:
        c_ens = celula('<span class="pill alerta">Falhou</span>', e(ens['codigo']))
    if tudo and all(r.get('passou') for r in tudo):
        r = tudo[0]
        extra = f' · {num(r["feito_mm"])} mm' if m['tipo'] == 'laser' else f' · {num(r["tempo_maquina_s"] / 60)} min'
        c_tudo = celula('<span class="pill ok">Passou</span>', f'{num(r["linhas"])} linhas{extra}')
    else:
        ruim = next((r for r in tudo if not r.get('passou')), None)
        c_tudo = celula('<span class="pill alerta">Falhou</span>', e(ruim['codigo']) if ruim else '')
    if par and par.get('passou'):
        c_par = celula('<span class="pill ok">Parou</span>', f'linha {num(par["linhas"])}')
    else:
        c_par = celula('<span class="pill alerta">Falhou</span>' if par else '<span class="pill">Não rodou</span>')
    of = oficial_por_id.get(pid)
    if not oficial:
        c_of = celula('<span class="pill">Não rodou</span>')
    elif not of:
        c_of = celula('<span class="pill">Não existe</span>')
    elif all(r.get('passou') for r in of['rodadas']):
        t = next((r for r in of['rodadas'] if r['modo'] == 'tudo'), None)
        nome_fw = 'grblHAL' if 'grblHAL' in of['firmware'] else 'GRBL 1.1h'
        c_of = celula('<span class="pill ok">Passou</span>', nome_fw)
    else:
        ruim = next(r for r in of['rodadas'] if not r.get('passou'))
        c_of = celula('<span class="pill alerta">Falhou</span>', e(ruim['modo']))
    esc = ' escolhida' if pid == 'creality-falcon2-22w' else ''
    return (f'<div class="ln{esc}"><div class="nm"><small>{e(fab)}</small>{e(mod)}</div><div class="cel">{e(prog_nome)}</div>'
            f'<div class="cel">{lig}</div>{c_ens}{c_tudo}{c_par}{c_of}</div>')


if sim:
    sims = sorted(sim['maquinas'], key=lambda m: (m['tipo'] != 'laser', m['nome'].lower()))
    envios = sum(len(m['rodadas']) for m in sims)
    falhas_sim = sum(1 for m in sims for r in m['rodadas'] if not r.get('passou'))
    of_rodadas = [r for m in (oficial or {}).get('maquinas', []) for r in m['rodadas']]
    of_maq = len((oficial or {}).get('maquinas', []))
    of_falhas = sum(1 for r in of_rodadas if not r.get('passou'))
    linhas_html = ''.join(linha_teste(m) for m in sims)
    cab3 = ('<div class="ln cab"><div>Máquina</div><div>Programa</div><div>Ligação</div><div>Ensaio</div>'
            '<div>Trabalho inteiro</div><div>Parar no meio</div><div>Oficial</div></div>')
    if oficial:
        caixa_of = (f'<div class="lbl">No firmware oficial</div><div class="valor">{len(of_rodadas)}<small>envios</small></div>'
                    f'<div class="pequeno">{of_maq} {"máquina" if of_maq == 1 else "máquinas"} · {"nenhuma falha" if not of_falhas else str(of_falhas) + " falha(s)"}</div>')
    else:
        caixa_of = '<div class="lbl">No firmware oficial</div><div class="pequeno">Ainda não rodou.</div>'
    lado3 = f"""
<div class="lado">
 <div class="lbl">Resumo</div>
 <div class="dupla" style="margin:8px 0 12px">
  <div><div class="valor">{len(sims)}<small>máquinas</small></div><div class="pequeno">laser e fresadora</div></div>
  <div><div class="valor">{envios}<small>envios</small></div>
   <div class="pequeno">{"nenhuma falha" if not falhas_sim else str(falhas_sim) + " falha(s)"}</div></div>
 </div>
 {caixa_of}
 <div class="linhafina"></div>
 <div class="lbl" style="margin-bottom:6px">Como cada teste funciona</div>
 <div class="check"><i>✓</i><div><b>Ensaio</b><small>A máquina lê o trabalho inteiro no modo de conferir ($C):
  aponta linha errada e não liga laser nem motor.</small></div></div>
 <div class="check"><i>✓</i><div><b>Trabalho inteiro</b><small>Todas as linhas, do começo ao fim, pelo cabo e pelo Wi-Fi.
  No laser, confere quantos milímetros de linha o laser fez.</small></div></div>
 <div class="check"><i>✓</i><div><b>Parar no meio</b><small>Aperta Parar na metade: a máquina para na hora e desliga o
  laser.</small></div></div>
 <div class="check"><i>✓</i><div><b>Firmware oficial</b><small>O programa aberto da placa (GRBL 1.1h ou grblHAL) roda
  no computador, no lugar da placa, e recebe o mesmo trabalho.</small></div></div>
 <div class="linhafina"></div>
 <div class="log">Placa <b>Marlin</b> não tem modo de conferir: o Filuna confere o arquivo no computador antes de mandar.
  <b>FluidNC</b> e <b>Marlin</b> foram testados só na máquina virtual do Filuna, por enquanto.</div>
</div>"""
    meio3 = f"""
<div class="meio" style="padding-right:24px">
 <div class="cab">
  <div><div class="lbl">Laser e CNC</div><div class="h1">Testes simulados</div>
   <div class="sub">Cada máquina recebe um trabalho de verdade, do começo ao fim, sem laser aceso nem motor girando.</div></div>
  <span class="pill {"ok" if not falhas_sim and not of_falhas else "alerta"}">{"Tudo passou" if not falhas_sim and not of_falhas else "Tem falha"}</span>
 </div>
 <div class="tabela">{cab3}{linhas_html}</div>
</div>"""
    corpo3 = (topo(f'<div class="btn">{ic("tela")} Ver a conversa</div><div class="btn primario">Rodar os testes de novo</div>')
              + f'<div class="corpo">{lado3}{meio3}</div>'
              + '<div class="base"><span>Enviar</span><span>Máquinas</span><span class="on">Testes simulados</span>'
                '<span>Teste de material</span><span>Histórico</span>'
                '<span class="fim">Nenhuma máquina de verdade foi ligada nestes testes.</span></div>')
    open(os.path.join(saida, 'laser-cnc-testes.html'), 'w').write(pagina(
        'Testes simulados', corpo3,
        '03 / Laser e CNC · testes simulados',
        'Dados de tests/maquinas_simuladas.py e tests/simulador_oficial.py',
        'Esboço · não ligado ao programa · aguardando aprovação do Anderson'))

print('ok')
