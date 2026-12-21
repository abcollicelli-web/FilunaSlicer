# Creality no Filuna (agente `crealityprint`) — 2.5.120

Ramo `filuna/2.5.120-creality`. Plano geral: `FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md` (seções 3, 5, 8, 11).
Marcas: [PROVADO] = conferido no código ou em teste; [PÚBLICO] = fonte aberta citada; [SUPOSIÇÃO] = só a impressora real confirma.

## 0. Resumo em palavras simples

- As Creality que conectam pela rede (K1, K2, Hi, Ender-3 V3/KE/V3 Plus) rodam **Klipper**. O Filuna fala com elas pelo
  **Moonraker** (porta 7125, ou 4408 pelo Fluidd) e, quando não há Moonraker (KE de fábrica), pelo **canal da Creality na
  porta 9999**.
- **O que mudou nesta versão (só no `CrealityPrintAgent`):**
  1. Cada comando agora tem **resposta real**: o Moonraker só responde depois que o Klipper executou; a recusa volta com o
     motivo em português simples ("Zere os eixos antes (botão Home).", "Aqueça o bico até 170 °C…").
  2. **Corrigido um risco:** antes, qualquer falha (até o Klipper recusar, ou um home que demorasse mais de 10 s) fazia o
     mesmo G-code ir **de novo** pela porta 9999 — um home podia rodar duas vezes. Agora a 9999 só é usada quando **não
     existe Moonraker** na impressora.
  3. Home, nivelamento e "aquecer e esperar" têm 180 s de espera (antes 10 s, e viravam "falhou").
  4. Parada de emergência vai por `/printer/emergency_stop` (o caminho do Fluidd/Mainsail).
  5. Prontos no agente, esperando a tela pedir (pedido A, seção 6): **luz** (9999 `lightSw`), **extrudar/recuar** (só
     com o bico a 170 °C ou mais, lido da impressora antes), **ventilador da caixa** e **auxiliar**.
- **A câmera WebRTC não foi tocada** (`camera_padrao` igual à 2.5.117/118).
- Nada aquece ou move sozinho: o agente só executa o que a tela pediu.

## 1. Modelos do catálogo (seção "creality", 59 modelos — `/root/trabalho/catalogo-modelos-120.txt`)

| Grupo | Modelos | Conecta pela rede? | Prova |
|---|---|---|---|
| K1 (com e sem CFS-C) | K1, K1C, K1 Max, K1 SE, K1_CFS-C, K1C_CFS-C, K1 Max_CFS-C, K1 SE_CFS-C, K1C 2025_CFS-C, K1 Max 2025_CFS-C | **Sim**: Klipper + Moonraker + 9999 | modelos em `Utils/CrealityPrint.cpp:378-390` (os "2025" não estão nessa lista: [SUPOSIÇÃO] respondem como K1C/K1 Max) |
| K2 | K2, K2 Plus, K2 Pro, K2 SE | **Sim**: Klipper + Moonraker + 9999 + câmera WebRTC 8000 | `Utils/CrealityPrint.cpp:378-381` (F021, F008, F012, F016); portas em [PÚBLICO] helixscreen (link na seção 8) |
| SPARKX i7 | SPARKX i7 | **Sim** (mesma família K2, código F022) | `Utils/CrealityPrint.cpp:382` |
| Ender-3 V3 KE | Ender-3 V3 KE | **Sim**: Klipper; de fábrica **sem Moonraker** (só 80 + 9999) | `Utils/CrealityPrint.cpp:361` (F005), `CrealityPrintAgent.hpp` comentário de `upload_gcode` |
| Klipper com Fluidd na 4408 | Ender-3 V3, Ender-3 V3 Plus, Hi | **Sim** (perfil do Orca aponta `:4408`, o Fluidd/Moonraker da Creality) | `resources/profiles/Creality/machine/Creality Hi 0.4 nozzle.json:176` e seção 5 |
| Sem prova de rede local | K3, SPARKX i8, Ender-5 Max, CR-M4, CR-M4 SE, Sermoon D3, D3 Pro, Sermoon M300, Sermoon V1 Pro, CR-10 Smart, CR-10 Smart Pro, GS-01..04, Z2, mBox | **?** sem fonte aberta conferida; não entram na tabela | — |
| Marlin sem rede | CR-10, CR-10 SE, CR-10S Pro V2, CR-20 Pro, CR-30, CR-6 SE, Ender-2 Pro, Ender-3, Ender-3 Max, Max Neo, Neo, S1, S1 Plus, S1 Pro, V2, V3 Mega, V3 Neo, V3 SE, V4, Ender-5 Plus, Ender-5 S1, Sonic_Ender-3 S1, Sonic_Ender-5 S1 | **Não conecta pela rede** (cartão SD/USB) | — |

## 2. Tabela de capacidades

Caminho comum (K1, K2, SPARKX i7, Hi, V3/V3 Plus): a tela manda `{"print":{"command":"gcode_line","param":G}}`
(`GUI/FilunaDispositivos.cpp:2017-2020`, G-code de `gcode_moonraker`, `:130-160`) → `MoonrakerPrinterAgent::handle_request`
(`Utils/MoonrakerPrinterAgent.cpp:1330-1356`) → **`CrealityPrintAgent::send_gcode_async`** (`Utils/CrealityPrintAgent.cpp:555`)
→ `creality_regras::executar` (`Utils/CrealityPrintAgent.hpp:281`). "Teste" = `tests/slic3rutils/test_filuna_creality_controles.cpp`;
"lab" = `/root/trabalho/lab-120-creality/rodar_lab.sh` (Moonraker e 9999 falsos).

| Controle | K1 (±CFS-C) | K2 / SPARKX i7 | KE de fábrica (sem Moonraker) | Comando exato | Prova | Impressora real? |
|---|---|---|---|---|---|---|
| bico | ✔ | ✔ | ✔ enviado sem confirmação | `M104 S<t>`; 9999: `{"nozzleTempControl":t}` | `FilunaDispositivos.cpp:134`; `CrealityPrint.cpp:593`, `:597`; lab "aquecer bico 200", "temperatura alta demais" | sim: texto da recusa de limite |
| mesa | ✔ | ✔ | ✔ sem confirmação | `M140 S<t>`; 9999: `{"bedTempControl":{"num":0,"val":t}}` | `:136`; `CrealityPrint.cpp:591`, `:601`; lab "mesa pelo 9999" | não para o caminho; sim para o texto |
| camara | ✘ (K1 não tem aquecedor de câmara) | ? K2 Plus/Pro têm `heater_generic chamber_heater`; K2/SE ? | ✘ | [PÚBLICO] 9999 `{"boxTempControl":t}` (ha_creality_ws `number.py`) ou `SET_HEATER_TEMPERATURE HEATER=chamber_heater TARGET=t` | só fonte pública | **sim** (não implementado) |
| home | ✔ | ✔ | ✔ sem confirmação | `G28` (espera até 180 s) | teste "Moonraker confirmou", lab "home (espera 2 s)" | sim: tempo real de um home |
| mover | ✔ | ✔ | ✔ sem confirmação | `G91\nG1 <E><d> F3000/600\nG90` | lab "mover antes do home" → "Zere os eixos antes (botão Home)." | sim: texto exato da recusa |
| extrudar | ✔ no agente (falta a tela: pedido A) | ✔ idem | ✘ (sem Moonraker não dá para ler o bico: recusa) | `M83\nG1 E<mm> F300`, 1–50 mm, só com bico ≥ 170 °C lido de `/printer/objects/query?extruder=temperature` | teste "extrudar so com bico >= 170 C"; lab "extrudar com bico frio/quente", "extrudar sem ler bico" | sim: o início de G-code volta a `M82`? |
| recuar | ✔ idem | ✔ idem | ✘ | `M83\nG1 E-<mm> F300` | idem | idem |
| carregar | ? | ? (CFS: macros `BOX_*` não confirmadas) | ✘ | — | nenhuma fonte aberta conferida | **sim** |
| descarregar | ? | ? | ✘ | — | idem | **sim** |
| luz | ✔ no agente (falta pedido A) | ✔ idem | ✔ | 9999: `{"method":"set","params":{"lightSw":0|1}}` | [PÚBLICO] ha_creality_ws `light.py`; teste "pedidos da tela"; lab "luz pelo 9999" | sim (K1 SE tem luz?) |
| ventilador | ✔ | ✔ | ✔ sem confirmação | `M106 S<0-255>` | `FilunaDispositivos.cpp:150-151` | não |
| ventilador_aux | ✔ no agente (falta pedido A) | ✔ idem | ✔ sem confirmação | `M106 P2 S<0-255>` | [PÚBLICO] ha_creality_ws `fan.py` (P0 peça, P1 caixa, P2 lateral); teste | sim (qual modelo tem) |
| ventilador_caixa | ✔ no agente (falta pedido A) | ✔ idem | ✔ sem confirmação | `M106 P1 S<0-255>` | idem | sim |
| velocidade | ✔ | ✔ | ✔ sem confirmação | `M220 S50/100/124/166`; [PÚBLICO] 9999 `{"setFeedratePct":p}` | `FilunaDispositivos.cpp:152-155` | não |
| pausar | ✔ com resposta real | ✔ | ✔ sem confirmação | `PAUSE`; [PÚBLICO] 9999 `{"pause":1}` | `MoonrakerPrinterAgent.cpp:2558-2562` → override; lab "pausar sem impressao" → "Não há impressão em andamento." | sim: texto da recusa |
| continuar | ✔ | ✔ | ✔ | `RESUME`; 9999 `{"pause":0}` | `:2564-2568` | sim |
| parar | ✔ | ✔ | ✔ | `CANCEL_PRINT`; 9999 `{"stop":1}` | `:2570-2574` | sim |
| emergencia | ✔ | ✔ | ✔ (9999 `gcodeCmd M112`) | `POST /printer/emergency_stop` | teste "emergencia"; lab "emergencia", "depois da emergencia" | sim |
| pular_peca | ✔ se o Klipper tiver `[exclude_object]` | ✔ idem | ✘ | `EXCLUDE_OBJECT NAME=<obj>` | `GUI/FilunaImpressao.cpp:1673`, `:1790` | **sim** (config de fábrica tem?) |
| arquivos | ? não está na tela da Creality | ? | ✘ | Moonraker `GET /server/files/list`; [PÚBLICO] 9999 `reqGcodeFile` (só lista inteira, ~150 KB no K1C) | — | sim |
| camera | ✔ MJPEG 8080 ou WebRTC 8000 | ✔ WebRTC 8000 | ? | `CrealityPrintAgent.cpp:518-553` (sem mudança) | `FILUNA/DETETIVE.md` seção 6 | já testada antes |
| enviar_e_imprimir | ✔ | ✔ | ✔ (HTTP 80 + início pela 9999) | seção 3 | `CrealityPrintAgent.cpp:408-490` | já em uso |
| CFS | leitura ✔ (CFS-C) | leitura ✔ | ✘ | 9999 `{"method":"get","params":{"boxsInfo":1}}` | `CrealityPrint.cpp:294`, `CrealityPrintAgent.cpp:306` | carregar/descarregar: sim |

Sem confirmação = o canal 9999 não diz se executou; o resultado vem como `ok=true, confirmado=false` e a tela deve dizer
"Enviado" (não "Feito").

## 3. Envio (só documentado; sem mudança)

- Hoje: `crealityprint` não começa com `filuna_`, então `FilunaImpressao::agente_filuna()` é falso
  (`GUI/FilunaImpressao.cpp:482-489`) e o envio vai pelo `PrintHost` do Orca (`GUI/Plater.cpp:22975-22995`): perfil sem
  host → IP da conectada como Moonraker (`FilunaImpressao.cpp:466-480`); 404 numa Creality → 2ª tentativa pelo caminho
  da Creality (`Utils/PrintHost.cpp:575-600`).
- O agente faria **igual** no caminho: Moonraker primeiro (`MoonrakerPrinterAgent::upload_gcode`), depois HTTP 80 + início
  pela 9999 (`CrealityPrintAgent.cpp:408-423`). **Diferente:** (a) o agente também tenta a Creality quando o Moonraker
  recebeu o arquivo mas recusou começar (caso K2 key60, `:467-490`), o `PrintHost` não; (b) o agente manda o mapa de cores
  do CFS só pela janela da Creality (`CrealityPrint::start_print_commands`), o `PrintHost` Moonraker não manda;
  (c) a 2ª tentativa do `PrintHost` só acontece com "404" no texto do erro — impressora desligada ou IP errado não tenta
  (correto).

## 4. Laboratório

`/root/trabalho/lab-120-creality/`:
- `moonraker_falso.py` — Moonraker falso (responde só quando "executou"; recusas com o texto do Klipper; `--sem-moonraker` = KE)
  e canal 9999 falso (WebSocket mínimo que grava cada `set`).
- `lab_creality.cpp` — usa as **regras reais** (`creality_regras::executar`) por sockets de verdade.
- `rodar_lab.sh` — 16 casos + confere o que chegou na 9999. `compilar_teste.sh` compila e roda só o teste novo.

## 5. Perfis do Orca com IP fixo (não mudados)

| Perfil (`resources/profiles/Creality/machine/`) | `print_host` / `print_host_webui` | `host_type` |
|---|---|---|
| Creality Hi 0.2, 0.4, 0.6, 0.8 nozzle | `http://172.23.209.71:4408/` | octoprint |
| Creality Ender-3 V3 0.8 nozzle | `http://172.23.209.71:4408/` | octoprint |
| Creality Ender-3 V3 Plus 0.8 nozzle | `http://172.23.209.71:4408/` | octoprint |
| Creality Sermoon V1 0.4 nozzle | `10.0.0.51` | (padrão) — modelo fora do catálogo |

**Efeito [PROVADO no código]:** `FilunaImpressao::host_da_conectada()` só usa o IP da impressora conectada quando o perfil
**não** tem `print_host` (`GUI/FilunaImpressao.cpp:470-472`). Com esses perfis, o "Imprimir" manda para `172.23.209.71`
(IP de exemplo da Creality), que não responde: o envio falha por tempo, e a 2ª tentativa (só com 404) não acontece. A
página web do perfil também aponta para lá (`GUI/Plater.cpp:4752`; o Filuna esconde essa aba). Correção: pedido C.

## 6. Pedidos para arquivos compartilhados (não mexi)

**A. `GUI/FilunaDispositivos.cpp`** (dono: tela/motor) — ligar os controles novos da Creality:
```cpp
// :125
    {"crealityprint", {"bico", "mesa", "home", "mover", "extrudar", "recuar", "luz", "ventilador", "ventilador_aux",
                       "ventilador_caixa", "velocidade", "emergencia"}},
// em controle(), junto dos outros limites (~:1955):
    else if (tipo == "extrudar" || tipo == "recuar")
        f["distancia"] = limitar("distancia", 1, 50);
// em controle(), ANTES de "} else if (agente_moonraker(o->printer_agent_id)) {" (~:2013):
    } else if (o->printer_agent_id == "crealityprint" && (tipo == "luz" || tipo == "extrudar" || tipo == "recuar" ||
                                                         tipo == "ventilador_aux" || tipo == "ventilador_caixa")) {
        r = o->publish_json(json{{"filuna", f}}, 1); // CrealityPrintAgent::send_message: luz pela 9999, o resto com espera
```
E na tela (`web/dispositivo.html`): pedir confirmação antes de extrudar/recuar (regra 8.6), como já é para mover/home.

**B. Resultado real na tela** (etapa E3): o agente guarda o último resultado em `CrealityPrintAgent::ultimo_resultado()`
(`Utils/CrealityPrintAgent.hpp:430`: `comando`, `resultado.ok`, `resultado.confirmado`, `resultado.motivo`, `pronto`).
A tela pode mostrar "Feito" (`ok && confirmado`), "Enviado" (`ok && !confirmado`), "A impressora recusou: <motivo>"
(`!ok`). O `gcode_line` já volta com `result: success/failed` verdadeiro (`MoonrakerPrinterAgent.cpp:1350-1353`).
Sugestão para a guarda única `FilunaResultados` da E3: o agente pode gravar lá em vez da guarda própria.

**C. `GUI/FilunaImpressao.cpp:470-472`** (dono: envio) — perfil de fábrica com IP de exemplo não pode vencer a impressora
conectada:
```cpp
    const Preset& pr = wxGetApp().preset_bundle->printers.get_edited_preset();
    const auto*   ph = pr.config.option<ConfigOptionString>("print_host");
    // Perfis de fábrica da Creality (Hi, Ender-3 V3/V3 Plus 0.8) trazem o IP de exemplo 172.23.209.71: vale a conectada
    const bool exemplo_de_fabrica = ph != nullptr && boost::contains(ph->value, "172.23.209.71");
    if (ph != nullptr && !ph->value.empty() && !exemplo_de_fabrica)
        return {};
```
(Se o dono preferir regra geral: ignorar `print_host` quando o perfil é de sistema e o cliente não editou.)

**D. `MoonrakerPrinterAgent.*`** — nenhum pedido: `send_gcode_async`, `send_message` e `send_message_to_printer` já são
virtuais.

## 7. O que foi e o que NÃO foi testado

Testado:
- Sintaxe de `Utils/CrealityPrintAgent.cpp` com os comandos reais da pasta teste-fisico: rc=0.
- `test_filuna_creality_controles.cpp` (13 casos, 111 conferências) compilado com as opções do alvo de testes e rodado.
- Laboratório: 16 casos + conferência da 9999, 0 falha.

NÃO testado:
- O programa inteiro não foi compilado (regra); a ligação `Http` (curl) → `RespostaHttp` em `CrealityPrintAgent.cpp:561-660`
  só passou pela sintaxe. No laboratório o HTTP é um cliente mínimo que imita os textos de erro do curl.
- Nada em impressora real. Os textos de recusa do Klipper vêm do código aberto do Klipper/Moonraker e do falso, não de uma K1/K2.
- `send_message` com `{"filuna":...}` só será exercido depois do pedido A.

## 8. Precisa de impressora real (com alguém presente)

1. Textos exatos de recusa (home, limite, temperatura, pausa) em K1C, K2 Plus e KE.
2. Tempo de um `G28` no K1 Max/K2 Plus (180 s basta?).
3. `lightSw` na K1 SE e K2 (tem luz? responde?).
4. `M106 P1`/`P2` em cada modelo (qual tem ventilador de caixa/lateral).
5. Câmara da K2 Plus/Pro: `chamber_heater` pelo Moonraker ou `boxTempControl` pela 9999.
6. Carregar/descarregar do CFS: nomes das macros (`BOX_*`?) — sem fonte aberta conferida.
7. `[exclude_object]` ligado na configuração de fábrica (pular peça).
8. Depois de Extrudar (`M83`), o início de G-code da Creality volta para `M82`?
9. KE de fábrica: a 9999 aceita `gcodeCmd` para `G28`/`G1`? (hoje usado só como 2ª via).

Fontes públicas: ha_creality_ws (github.com/3dg1luk43/ha_creality_ws, arquivos `light.py`, `fan.py`, `number.py`,
`coordinator.py`, `const.py`); HelixScreen, página da K2 (helixscreen-website.pages.dev/dev/printers/creality-k2/);
Moonraker (`/printer/gcode/script`, `/printer/emergency_stop`, `/printer/objects/query`).
