#!/usr/bin/env python3
"""Cobertura da Autoajuda do Filuna Slicer (regra 6 do AGENTS.md).

Monta, a partir do código, a lista de tudo o que o cliente pode acessar e confere se cada item tem cartão de autoajuda
em português, inglês e espanhol. Ninguém precisa manter a lista à mão: ela sai do código.

O que entra na lista:
  1. Parâmetros visíveis: as chaves usadas nas telas de configuração em src/slic3r/GUI/Tab.cpp
     (append_single_option_line, get_option, append_option_line, create_single_option_line e as listas de chaves
     percorridas por essas chamadas) que existem em src/libslic3r/PrintConfig.cpp. As telas de resina (SLA) ficam de
     fora: o Filuna só tem impressoras de filamento e essas telas nunca aparecem.
  2. Ferramentas da barra de cima da área 3D ("ferramenta:<nome>", de GLCanvas3D.cpp) e gizmos ("gizmo:<ícone>", de
     GLGizmosManager.cpp).
  3. Abas, botões e menus do programa ("aba:", "botao:", "menu:"): a lista fica em
     resources/filuna/autoajuda/interface.json, junto com o arquivo e o trecho de código de onde cada um vem; o script
     confere que o trecho ainda existe no arquivo (se o código mudar, o teste avisa).
  4. Telas Filuna (resources/web/filuna/*.html e *.js, também as do dono, Admin e Servidor, e a Início em resources/web/homepage): cada
     data-ajuda="<chave>" tem que ter texto em resources/web/filuna/autoajuda-textos.js, e o texto (título e corpo) tem
     tradução em i18n/en.json e i18n/es.json. Também confere que todo botão, onclick, aba, item de menu ou de navegação,
     escrito no HTML ou montado em texto no JavaScript, tem data-ajuda.

Uso:
  python3 FILUNA/scripts/autoajuda_cobertura.py              # mostra os números e o que falta
  python3 FILUNA/scripts/autoajuda_cobertura.py --verificar  # idem, e sai com erro se faltar algo (teste/CI)
  python3 FILUNA/scripts/autoajuda_cobertura.py --lista      # imprime a lista de chaves (uma por linha)
  python3 FILUNA/scripts/autoajuda_cobertura.py --faltando   # imprime só as chaves sem cartão (JSON)

Só lê arquivos; não instala nada e não compila nada.
"""

import argparse
import json
import os
import re
import sys

RAIZ = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
TAB = os.path.join(RAIZ, "src", "slic3r", "GUI", "Tab.cpp")
# Outras telas que mostram parâmetros com o mesmo campo (Field) e por isso com o mesmo cartão.
OUTRAS_TELAS = [os.path.join(RAIZ, "src", "slic3r", "GUI", "PhysicalPrinterDialog.cpp")]
# Listas de chaves que o Tab.cpp percorre (publishable_printer_retraction_options e publishable_printer_z_hop_options).
PUBLICAVEIS = os.path.join(RAIZ, "src", "libslic3r", "PublishSettings.cpp")
PRINTCONFIG = os.path.join(RAIZ, "src", "libslic3r", "PrintConfig.cpp")
CANVAS = os.path.join(RAIZ, "src", "slic3r", "GUI", "GLCanvas3D.cpp")
GIZMOS = os.path.join(RAIZ, "src", "slic3r", "GUI", "Gizmos", "GLGizmosManager.cpp")
PASTA_AJUDA = os.path.join(RAIZ, "resources", "filuna", "autoajuda")
INTERFACE = os.path.join(PASTA_AJUDA, "interface.json")
IDIOMAS = {"pt": "pt_BR.json", "en": "en_US.json", "es": "es_ES.json"}
WEB = os.path.join(RAIZ, "resources", "web", "filuna")
WEB_TEXTOS = os.path.join(WEB, "autoajuda-textos.js")
WEB_DIC = {"en": os.path.join(WEB, "i18n", "en.json"), "es": os.path.join(WEB, "i18n", "es.json")}

CHAVE_RE = re.compile(r'"([a-z][a-z0-9_]*)(?:#\d+)?"')


def ler(caminho):
    with open(caminho, encoding="utf-8") as f:
        return f.read()


def sem_comentarios(codigo):
    """Tira comentários // e /* */ sem estragar strings."""
    saida, i, n = [], 0, len(codigo)
    while i < n:
        c = codigo[i]
        if c == '"' or c == "'":
            j = i + 1
            while j < n and codigo[j] != c:
                j += 2 if codigo[j] == "\\" else 1
            saida.append(codigo[i:j + 1])
            i = j + 1
        elif codigo.startswith("//", i):
            j = codigo.find("\n", i)
            i = n if j < 0 else j
        elif codigo.startswith("/*", i):
            j = codigo.find("*/", i + 2)
            trecho = codigo[i:(n if j < 0 else j + 2)]
            saida.append("\n" * trecho.count("\n"))
            i = n if j < 0 else j + 2
        else:
            saida.append(c)
            i += 1
    return "".join(saida)


def chaves_printconfig():
    """Chaves definidas em PrintConfig.cpp (literais, listas percorridas e as montadas com prefixo + eixo)."""
    codigo = sem_comentarios(ler(PRINTCONFIG))
    chaves = set(re.findall(r'(?:this->)?add(?:_nullable|_belt_remap)?\(\s*"([a-z0-9_]+)"', codigo))
    # for (const char* key : {"a", "b"}) { def = this->add(key, ...) }
    for lista in re.findall(r'for\s*\([^:]*:\s*\{([^}]*)\}\s*\)', codigo):
        chaves.update(re.findall(r'"([a-z][a-z0-9_]+)"', lista))
    # listas de chaves (filament_extruder_override_keys e afins)
    for lista in re.findall(r'(?:std::vector<std::string>|std::set<std::string>|t_config_option_keys)\s+\w+\s*=\s*\{([^}]*)\}', codigo):
        chaves.update(re.findall(r'"([a-z][a-z0-9_]+)"', lista))
    # this->add("machine_max_speed_" + axis.name, ...)
    for prefixo in re.findall(r'this->add\(\s*"([a-z0-9_]+_)"\s*\+', codigo):
        for eixo in ("x", "y", "z", "e"):
            chaves.add(prefixo + eixo)
    return chaves


def faixas_sla(codigo):
    """Trechos de Tab.cpp que só montam telas de resina (SLA)."""
    faixas = []
    for m in re.finditer(r'^void (TabPrinter::build_sla|TabSLAMaterial::\w+|TabSLAPrint::\w+)\(', codigo, re.M):
        ini = m.start()
        prox = re.search(r'^(void|bool|int|std::|wxSizer|PageShp|static|Tab\w*::)\S*', codigo[m.end():], re.M)
        fim = m.end() + (prox.start() if prox else len(codigo) - m.end())
        faixas.append((ini, fim))
    return faixas


CHAMADAS_TELA = re.compile(
    r'(append_single_option_line|get_option|create_single_option_line|append_option_line\s*\(\s*\w+\s*,)\s*\(?\s*'
    r'"([a-z][a-z0-9_]*)(?:#\d+)?"\s*(\+\s*\w+)?')


def parametros_visiveis():
    """Chaves de parâmetro que aparecem nas telas de configuração (Processo, Filamento, Impressora, Objeto, Placa)."""
    codigo = sem_comentarios(ler(TAB))
    sla = faixas_sla(codigo)
    definidas = chaves_printconfig()

    def em_sla(pos):
        return any(a <= pos < b for a, b in sla)

    visiveis = set()
    for m in CHAMADAS_TELA.finditer(codigo):
        if em_sla(m.start()):
            continue
        chave = m.group(2)
        if m.group(3):  # "machine_max_acceleration_" + axis
            visiveis.update(k for k in definidas if k.startswith(chave) and len(k) - len(chave) <= 12
                            and re.fullmatch(r"[a-z]+", k[len(chave):]))
        else:
            visiveis.add(chave)
    # listas percorridas por um laço que monta linhas: for (... : { "a", "b" }) { ...get_option(opt_key... }
    for m in re.finditer(r'for\s*\([^:;]*:\s*\{([^}]*)\}\s*\)\s*\{?', codigo):
        if em_sla(m.start()):
            continue
        corpo = codigo[m.end():m.end() + 600]
        if re.search(r'(append_single_option_line|get_option|append_option_line|create_single_option_line|append_\w+_option)\s*\(', corpo):
            visiveis.update(re.findall(r'"([a-z][a-z0-9_]+)"', m.group(1)))
    # const std::vector<std::string> speed_axes{ "machine_max_speed_x", ... } percorrido logo abaixo
    for m in re.finditer(r'std::vector<std::string>\s*&?\s*(\w+)\s*\{([^}]*)\}', codigo):
        if em_sla(m.start()):
            continue
        nome, lista = m.group(1), m.group(2)
        resto = codigo[m.end():m.end() + 800]
        if re.search(r'for\s*\([^)]*:\s*' + re.escape(nome) + r'\s*\)', resto):
            visiveis.update(k for k in re.findall(r'"([a-z][a-z0-9_]+)"', lista) if k in definidas)
    for outra in OUTRAS_TELAS:
        for m in CHAMADAS_TELA.finditer(sem_comentarios(ler(outra))):
            visiveis.add(m.group(2))
    # for (const PublishablePrinterOption& opt : publishable_printer_retraction_options()) append_single_option_line(opt.key...)
    pub = sem_comentarios(ler(PUBLICAVEIS))
    for funcao in re.findall(r'publishable_printer_\w+_options\(\)', codigo):
        m = re.search(re.escape(funcao) + r'\s*\{(.*?)return options;', pub, re.S)
        if m:
            visiveis.update(re.findall(r'\{\s*"([a-z][a-z0-9_]+)"\s*,', m.group(1)))
    return sorted(k for k in visiveis if k in definidas), sorted(k for k in visiveis if k not in definidas)


def ferramentas():
    """Itens da barra de cima da área 3D (GLToolbar) e ícones dos gizmos."""
    codigo = sem_comentarios(ler(CANVAS))
    # "start_seperator" é só o separador entre os grupos de ícones: não tem nada para o mouse
    nomes = set(re.findall(r'\bitem\.name\s*=\s*"([a-z_0-9]+)"', codigo)) - {"start_seperator"}
    giz = sem_comentarios(ler(GIZMOS))
    icones = set()
    for linha in giz.splitlines():
        if "m_gizmos.emplace_back" in linha or "set_icon_filename" in linha:
            for ic in re.findall(r'"([a-z_0-9]+)\.svg"', linha):
                icones.add(re.sub(r"_dark$", "", ic))
    return sorted("ferramenta:" + n for n in nomes), sorted("gizmo:" + i for i in icones)


def interface():
    """Abas, botões e menus do programa (resources/filuna/autoajuda/interface.json)."""
    if not os.path.exists(INTERFACE):
        return [], ["falta " + os.path.relpath(INTERFACE, RAIZ)]
    dados = json.loads(ler(INTERFACE))
    chaves, erros = [], []
    for item in dados.get("itens", []):
        chave, arq, trecho = item.get("chave"), item.get("arquivo"), item.get("trecho")
        chaves.append(chave)
        if not arq or not trecho:
            erros.append(chave + ": sem arquivo/trecho de origem")
            continue
        caminho = os.path.join(RAIZ, arq)
        if not os.path.exists(caminho) or trecho not in ler(caminho):
            erros.append(chave + ": o trecho de origem não está mais em " + arq + " (" + trecho + ")")
    return chaves, erros


# ---------------------------------------------------------------- menus da barra de cima
MAINFRAME = os.path.join(RAIZ, "src", "slic3r", "GUI", "MainFrame.cpp")
TOPBAR = os.path.join(RAIZ, "src", "slic3r", "GUI", "BBLTopbar.cpp")
MENU_FUNCOES = ("generate_help_menu", "add_common_view_menu_items", "init_menubar_as_editor")
MENU_CHAMADA = re.compile(r'\b(append_menu_item|append_shortcut_item|append_menu_check_item|append_menu_radio_item|'
                          r'append_submenu|AddDropDownSubMenu|AppendSubMenu)\s*(?=\()')
MENU_ROTULO = re.compile(r'_L(?:_CONTEXT)?\(\s*"((?:[^"\\]|\\.)*)"\s*(?:,\s*"((?:[^"\\]|\\.)*)")?\s*\)')


def sem_mac(codigo):
    """Tira os trechos só do macOS (#ifdef __APPLE__ e o #else de #ifndef __APPLE__) e os #if 0. No Mac os menus são os
    do sistema e o cartão de menu não aparece; no Windows e no Linux vale o resto."""
    saida, pilha = [], []
    for linha in codigo.split("\n"):
        s = linha.strip().replace(" ", "")
        if s.startswith("#if"):
            fora = s.startswith("#ifdef__APPLE__") or s == "#if0" or ("defined(__APPLE__)" in s and "!defined(__APPLE__)" not in s)
            pilha.append(not fora)
            saida.append("")
        elif s.startswith("#else"):
            pilha[-1] = not pilha[-1]
            saida.append("")
        elif s.startswith("#elif"):
            pilha[-1] = False
            saida.append("")
        elif s.startswith("#endif"):
            pilha.pop()
            saida.append("")
        else:
            saida.append(linha if all(pilha) else "")
    return "\n".join(saida)


def corpo_funcao(codigo, nome):
    m = re.search(r'MainFrame::' + nome + r'\(', codigo)
    if not m:
        return ""
    i = codigo.find("{", m.end())
    nivel, j = 1, i + 1
    while nivel and j < len(codigo):
        nivel += (codigo[j] == "{") - (codigo[j] == "}")
        j += 1
    return codigo[i + 1:j]


def argumentos(codigo, i):
    """Texto entre os parênteses da chamada que começa em i (o '(')."""
    nivel, j = 0, i
    while j < len(codigo):
        ch = codigo[j]
        if ch == '"':
            j += 1
            while j < len(codigo) and codigo[j] != '"':
                j += 2 if codigo[j] == "\\" else 1
        elif ch == "(":
            nivel += 1
        elif ch == ")":
            nivel -= 1
            if nivel == 0:
                return codigo[i:j + 1]
        j += 1
    return codigo[i:]


def menus_barra():
    """Itens dos menus do logo (Arquivo, Editar, Ver, Ajuda, Preferências...) no Windows e no Linux. A chave é
    "barra:<texto original do item>" com "|<contexto>" quando o texto tem contexto (_L_CONTEXT); os itens de texto que
    muda (Sobre, Novidades, telas Filuna) usam a chave dada em FilunaAutoajuda::marcar_item. O menu de calibração da
    barra fica de fora: a barra Filuna não tem esse botão (a calibração fica na aba Calibração)."""
    codigo = sem_mac(sem_comentarios(ler(MAINFRAME)))
    chaves, erros = [], []
    for funcao in MENU_FUNCOES:
        corpo = corpo_funcao(codigo, funcao)
        if not corpo:
            erros.append("MainFrame.cpp: não achei " + funcao)
            continue
        for m in MENU_CHAMADA.finditer(corpo):
            args = argumentos(corpo, m.end())
            if "GetCalibMenu" in args or re.match(r'\(\s*input_shaping_menu\b', args):
                continue
            inicio = corpo.rfind(";", 0, m.start())
            marcado = list(re.finditer(r'marcar_item\s*\(', corpo[inicio + 1:m.start()]))
            if marcado:
                # FilunaAutoajuda::marcar_item(append_...(...), "barra:..."): a chave vem depois da chamada do item
                abre = inicio + 1 + marcado[-1].end() - 1
                k = re.search(r'"(barra:[^"]+)"', argumentos(corpo, abre)[len("(") + len(args):])
                if k:
                    chaves.append(k.group(1))
                continue
            r = MENU_ROTULO.search(args)
            if not r:
                linha = corpo[:m.start()].count("\n")
                erros.append("MainFrame.cpp (%s): item de menu sem _L nem marcar_item: %s" % (funcao, re.sub(r"\s+", " ", args)[:70]))
                continue
            chaves.append("barra:" + r.group(1) + ("|" + r.group(2) if r.group(2) else ""))
    # chaves dadas à mão (telas Filuna no menu do logo): FilunaTela{"...", TAB_..., "barra:..."}
    chaves += re.findall(r'FilunaTela\{[^}]*"(barra:[^"]+)"\}', codigo)
    # o submenu Arquivo entra no menu do logo pela barra
    chaves += ["barra:" + t for t in re.findall(r'm_top_menu\.Insert\(\s*0\s*,[^;]*_L\("([^"]+)"\)', sem_comentarios(ler(TOPBAR)))]
    vistas, unicas = set(), []
    for k in chaves:
        if k not in vistas:
            vistas.add(k)
            unicas.append(k)
    return unicas, erros


# ---------------------------------------------------------------- Configurações (parte Filuna)
PREFS = os.path.join(RAIZ, "src", "slic3r", "GUI", "Preferences.cpp")


def preferencias():
    """Opções da parte Filuna das Configurações (de "//// GENERAL > Filuna" até a parte seguinte) e o Idioma: cada linha
    passa por filuna_cartao_pref(..., "pref:<opção>"). Uma opção nova sem isso aparece como erro."""
    codigo = sem_comentarios(ler(PREFS))
    bruto = ler(PREFS)
    a, b = bruto.find("//// GENERAL > Filuna"), bruto.find("//// GENERAL > Features")
    erros = []
    if a < 0 or b < 0:
        return [], ["Preferences.cpp: não achei a parte Filuna das Configurações"]
    secao = sem_comentarios(bruto[a:b])
    chaves = re.findall(r'filuna_cartao_pref\([^;]*?"(pref:[a-z0-9_]+)"\s*\)', secao, re.S)
    # cada create_item_* (menos os títulos) dentro da parte Filuna precisa estar dentro de filuna_cartao_pref
    for m in re.finditer(r'\b(create_item_(?!title)\w+)\s*\(', secao):
        inicio = secao.rfind(";", 0, m.start())
        trecho = secao[inicio + 1:m.start()]
        if "filuna_cartao_pref" in trecho:
            continue
        # create_item_combobox_base devolve a linha numa variável que depois entra em filuna_cartao_pref
        var = re.search(r'auto\s*\[\s*(\w+)', trecho)
        if var and re.search(r'filuna_cartao_pref\(\s*' + var.group(1) + r'\s*,', secao):
            continue
        erros.append("Preferences.cpp: opção da parte Filuna sem cartão (%s)" % re.sub(r"\s+", " ", secao[m.start():m.start() + 70]))
    idioma = re.search(r'filuna_cartao_pref\(\s*create_item_language_combobox\([^;]*?"(pref:[a-z_]+)"', codigo, re.S)
    if idioma:
        chaves.insert(0, idioma.group(1))
    else:
        erros.append("Preferences.cpp: a linha do Idioma não passa por filuna_cartao_pref")
    return chaves, erros


# ---------------------------------------------------------------- controles da Visualização
GCODEVIEWER = os.path.join(RAIZ, "src", "slic3r", "GUI", "GCodeViewer.cpp")
IMSLIDER = os.path.join(RAIZ, "src", "slic3r", "GUI", "IMSlider.cpp")
VGCODE_TIPOS = os.path.join(RAIZ, "src", "libvgcode", "include", "Types.hpp")


def corpo_de(codigo, inicio_re):
    m = re.search(inicio_re, codigo)
    if not m:
        return ""
    i = codigo.find("{", m.end())
    nivel, j = 1, i + 1
    while nivel and j < len(codigo):
        nivel += (codigo[j] == "{") - (codigo[j] == "}")
        j += 1
    return codigo[i + 1:j]


def visualizacao():
    """Controles da Visualização e da cena 3D (desenhados com ImGui): legenda (botões, esquema de cores e cada tipo,
    cada tipo de linha, cada opção), barras de camadas e de movimentos, botão de uma camada, menu da barra de camadas,
    botões do canto da cena e o menu deles, e o cubo de vistas. Chaves "visualizar:...". Um tipo de linha ou opção
    novo no libvgcode sem nome em filuna_nome_do_papel / filuna_nome_da_opcao aparece como erro."""
    chaves, erros = [], []
    gv = sem_comentarios(ler(GCODEVIEWER))
    canvas = sem_comentarios(ler(CANVAS))
    slider = sem_comentarios(ler(IMSLIDER))
    for codigo in (gv, slider, canvas):
        chaves += [k for k in re.findall(r'imgui_cartao\(\s*"(visualizar:[a-z0-9_:]+)"', codigo) if not k.endswith(":")]
    if "visualizar:tipo:" in gv:
        mapa = corpo_de(gv, r'view_type_config_map\(\)\s*\n?\{')
        chaves += ["visualizar:tipo:" + n for n in re.findall(r'\{\s*"([a-z_]+)"\s*,\s*libvgcode::EViewType::', mapa)]
    else:
        erros.append("GCodeViewer.cpp: o esquema de cores não tem cartão por tipo (visualizar:tipo:)")
    tipos = sem_comentarios(ler(VGCODE_TIPOS))
    for enum, funcao, prefixo in (("EGCodeExtrusionRole", "filuna_nome_do_papel", "visualizar:papel:"),
                                  ("EOptionType", "filuna_nome_da_opcao", "visualizar:opcao:")):
        nomes = re.findall(r'return\s+"([A-Za-z]+)"\s*;', corpo_de(gv, r'\b' + funcao + r'\('))
        if not nomes:
            erros.append("GCodeViewer.cpp: falta " + funcao)
            continue
        chaves += [prefixo + n for n in nomes]
        lista = corpo_de(tipos, r'enum class ' + enum + r'\b[^{]*')
        valores = [v for v in re.findall(r'^\s*([A-Z][A-Za-z]+)\s*,', lista, re.M) if v not in ("None", "COUNT")]
        if enum == "EOptionType":
            # só as opções que a legenda mostra numa linha própria (append_option_item)
            uso = corpo_de(gv, r'auto append_option_item\s*=\s*\[[^\]]*\]\s*\([^)]*\)')
            valores = [v for v in valores if re.search(r'type\s*==\s*libvgcode::EOptionType::' + v + r'\b', uso)]
        for v in valores:
            if v not in nomes:
                erros.append("GCodeViewer.cpp: %s::%s sem nome em %s (fica sem cartão)" % (enum, v, funcao))
    menu_cena = corpo_de(canvas, r'void GLCanvas3D::_render_canvas_toolbar\(\)')
    if "imgui_cartao_rotulo" in menu_cena:
        chaves += ["visualizar:cena:" + n for n in re.findall(r'create_menu_item\(\s*_utf8\(L\("([^"]+)"\)\)', menu_cena)]
    else:
        erros.append("GLCanvas3D.cpp: os itens do menu da cena não têm cartão (visualizar:cena:)")
    vistas, unicas = set(), []
    for k in chaves:
        if k not in vistas:
            vistas.add(k)
            unicas.append(k)
    return unicas, erros


def carregar_cartoes():
    cartoes, erros = {}, []
    for idioma, nome in IDIOMAS.items():
        caminho = os.path.join(PASTA_AJUDA, nome)
        if not os.path.exists(caminho):
            erros.append("falta " + os.path.relpath(caminho, RAIZ))
            cartoes[idioma] = {}
            continue

        def sem_repetidas(pares, nome=nome):
            vistos = {}
            for k, v in pares:
                if k in vistos:
                    erros.append(nome + ": chave repetida " + k)
                vistos[k] = v
            return vistos
        try:
            dados = json.loads(ler(caminho), object_pairs_hook=sem_repetidas)
        except ValueError as e:
            erros.append(nome + ": JSON inválido (" + str(e) + ")")
            dados = {}
        for k, v in dados.items():
            if k.startswith("_"):
                continue
            if not isinstance(v, dict):
                erros.append(nome + ": " + k + " não é um cartão")
                continue
            for campo in ("titulo", "oque", "efeito"):
                if not isinstance(v.get(campo), str) or not v.get(campo).strip():
                    erros.append(nome + ": " + k + " com '" + campo + "' vazio")
        cartoes[idioma] = {k: v for k, v in dados.items() if not k.startswith("_")}
    pt = set(cartoes.get("pt", {}))
    for idioma in ("en", "es"):
        outro = set(cartoes.get(idioma, {}))
        if pt and outro and pt != outro:
            erros.append(IDIOMAS[idioma] + ": chaves diferentes do pt_BR.json (faltam " + str(sorted(pt - outro)[:5]) +
                         ", sobram " + str(sorted(outro - pt)[:5]) + ")")
    return cartoes, erros


# ---------------------------------------------------------------- telas web
AJUDA_RE = re.compile(r'data-ajuda\s*=\s*\\?["\']([a-z0-9_.:\-]+)\\?["\'](?!\s*\+)')
AJUDA_JS_RE = re.compile(r'(?:dataset\.ajuda\s*=\s*|setAttribute\(\s*["\']data-ajuda["\']\s*,\s*)["\']([a-z0-9_.:\-]+)["\']')


def textos_web():
    """Lê window.FILUNA_AUTOAJUDA de autoajuda-textos.js (um objeto JSON dentro do arquivo)."""
    if not os.path.exists(WEB_TEXTOS):
        return {}, ["falta " + os.path.relpath(WEB_TEXTOS, RAIZ)]
    js = ler(WEB_TEXTOS)
    m = re.search(r'/\*\s*JSON\s*\*/(.*)/\*\s*FIM\s*\*/', js, re.S)
    if not m:
        return {}, ["autoajuda-textos.js sem os marcadores /*JSON*/ ... /*FIM*/"]
    erros = []

    def sem_repetidas(pares):
        vistos = {}
        for k, v in pares:
            if k in vistos:
                erros.append("autoajuda-textos.js: chave repetida " + k)
            vistos[k] = v
        return vistos
    try:
        dados = json.loads(m.group(1), object_pairs_hook=sem_repetidas)
    except ValueError as e:
        return {}, ["autoajuda-textos.js: JSON inválido (" + str(e) + ")"]
    for k, v in dados.items():
        if not isinstance(v, dict) or not str(v.get("titulo", "")).strip() or not str(v.get("texto", "")).strip():
            erros.append("autoajuda-textos.js: " + k + " sem título ou texto")
    return dados, erros


# Telas Filuna: resources/web/filuna (também as do dono, admin.* e servidor.*; menos as bibliotecas) e a Início
# (homepage/index.html e homepage/js/filuna-*.js). Os botões montados em texto dentro do JavaScript contam também.
WEB_FORA = ("autoajuda.js", "autoajuda-textos.js", "mpegts.js", "qr.js")
TAG_RE = re.compile(r'<(button|a|div|span|li|label|img|td|tr|section|article)\b([^<>]*)>', re.S)


def arquivos_web():
    for nome in sorted(os.listdir(WEB)):
        if not (nome.endswith(".html") or nome.endswith(".js")) or nome in WEB_FORA or nome.endswith(".test.js"):
            continue
        yield os.path.join(WEB, nome)
    casa = os.path.join(RAIZ, "resources", "web", "homepage")
    yield os.path.join(casa, "index.html")
    for nome in sorted(os.listdir(os.path.join(casa, "js"))):
        if nome.startswith("filuna-") and nome.endswith(".js"):
            yield os.path.join(casa, "js", nome)


def e_acao(tag, attrs):
    """Botão, onclick, aba, item de menu ou de navegação: o que o cliente clica."""
    if tag == "button" or re.search(r'\bon[cC]lick\s*=', attrs):
        return True
    if re.search(r'role\s*=\s*\\?["\'](tab|button|menuitem)', attrs):
        return True
    return bool(re.search(r'class\s*=\s*\\?["\'][^"\']*\b(aba|tab|menu-item|item-menu|nav|FiBtn|btn|botao)\b', attrs))


def usos_web():
    """Chaves data-ajuda usadas nas telas e elementos de ação (no HTML ou montados no JS) sem data-ajuda."""
    usadas, sem = {}, []
    for caminho in arquivos_web():
        nome = os.path.relpath(caminho, os.path.join(RAIZ, "resources", "web"))
        texto = ler(caminho)
        for chave in AJUDA_RE.findall(texto) + AJUDA_JS_RE.findall(texto):
            usadas.setdefault(chave, set()).add(nome)
        limpo = re.sub(r'<!--.*?-->', lambda c: "\n" * c.group(0).count("\n"), texto, flags=re.S)
        for m in TAG_RE.finditer(limpo):
            tag, attrs = m.group(1), m.group(2)
            if e_acao(tag, attrs) and "data-ajuda" not in attrs:
                linha = limpo.count("\n", 0, m.start()) + 1
                sem.append("%s:%d <%s%s>" % (nome, linha, tag, re.sub(r"\s+", " ", attrs)[:70]))
    return usadas, sem


def tem_traducao(texto, dic):
    frases = dic.get("frases", {})
    return texto in frases and str(frases[texto]).strip() != ""


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--verificar", action="store_true", help="sai com erro se faltar algum cartão")
    ap.add_argument("--lista", action="store_true", help="imprime todas as chaves esperadas")
    ap.add_argument("--faltando", action="store_true", help="imprime as chaves sem cartão (JSON)")
    a = ap.parse_args()

    params, nao_definidas = parametros_visiveis()
    ferr, giz = ferramentas()
    intf, erros_intf = interface()
    menus, erros_menus = menus_barra()
    prefs, erros_prefs = preferencias()
    vis, erros_vis = visualizacao()
    esperadas = params + ferr + giz + intf + menus + prefs + vis
    if a.lista:
        print("\n".join(esperadas))
        return 0

    cartoes, erros = carregar_cartoes()
    erros += erros_intf + erros_menus + erros_prefs + erros_vis
    faltando = {idioma: [k for k in esperadas if k not in cartoes.get(idioma, {})] for idioma in IDIOMAS}

    web, erros_web = textos_web()
    erros += erros_web
    usadas, sem_ajuda = usos_web()
    dics = {}
    for idioma, caminho in WEB_DIC.items():
        try:
            dics[idioma] = json.loads(ler(caminho))
        except (OSError, ValueError) as e:
            erros.append(os.path.relpath(caminho, RAIZ) + ": " + str(e))
            dics[idioma] = {}
    web_sem_texto = sorted(k for k in usadas if k not in web)
    web_sem_trad = {idioma: sorted({t for k, v in web.items() for t in (v.get("titulo", ""), v.get("texto", ""))
                                    if t and not tem_traducao(t, dics[idioma])}) for idioma in WEB_DIC}

    if a.faltando:
        print(json.dumps({"parametros_e_ferramentas": faltando, "web_sem_texto": web_sem_texto,
                          "web_sem_traducao": web_sem_trad, "web_sem_data_ajuda": sem_ajuda}, ensure_ascii=False, indent=1))
        return 0

    print("Autoajuda — cobertura a partir do código")
    print("  parâmetros visíveis: %d · ferramentas: %d · gizmos: %d · abas/botões/menus: %d · menus da barra de cima: %d · Configurações (Filuna e Idioma): %d · Visualização: %d" %
          (len(params), len(ferr), len(giz), len(intf), len(menus), len(prefs), len(vis)))
    for idioma, nome in IDIOMAS.items():
        print("  %-11s %4d cartões, faltam %d" % (nome, len(cartoes.get(idioma, {})), len(faltando[idioma])))
    print("  telas web: %d chaves data-ajuda em uso, %d textos; sem texto: %d; sem data-ajuda: %d" %
          (len(usadas), len(web), len(web_sem_texto), len(sem_ajuda)))
    for idioma in WEB_DIC:
        print("  telas web em %s: %d frases sem tradução" % (idioma, len(web_sem_trad[idioma])))
    if nao_definidas:
        print("  aviso: chaves em Tab.cpp que não existem em PrintConfig.cpp (fora da conta): " + ", ".join(nao_definidas))

    problemas = list(erros)
    for idioma in IDIOMAS:
        for k in faltando[idioma]:
            problemas.append(IDIOMAS[idioma] + ": falta o cartão " + k)
    problemas += ["data-ajuda sem texto: %s (em %s)" % (k, ", ".join(sorted(usadas[k]))) for k in web_sem_texto]
    for idioma in WEB_DIC:
        problemas += ["i18n/%s.json: falta a tradução de %r" % (idioma, t) for t in web_sem_trad[idioma]]
    problemas += ["sem data-ajuda: " + s for s in sem_ajuda]

    for p in problemas[:60]:
        print("FALTA  " + p)
    if len(problemas) > 60:
        print("... e mais %d" % (len(problemas) - 60))
    if not problemas:
        print("ok: tudo coberto nos 3 idiomas")
    return 1 if (a.verificar and problemas) else 0


if __name__ == "__main__":
    sys.exit(main())
