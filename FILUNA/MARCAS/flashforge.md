# Flashforge no Filuna — controles de verdade (agente `filuna_flashforge_lan`)

Versão: 21/12/2026 · ramo `filuna/2.5.120-flashforge` (base `f49ab70318`) · arquivos do agente:
`src/slic3r/Utils/FilunaFlashforgeAgent.{hpp,cpp}` · teste: `tests/slic3rutils/test_filuna_flashforge_controles.cpp`
· laboratório: `/root/trabalho/lab-120-flashforge/` (fora do repositório).

Marcas: **[FONTE]** = documentado em fonte pública (abaixo); **[LAB]** = provado na Flashforge falsa;
**[REAL]** = só uma impressora de verdade, com alguém presente, confirma. Nenhum comando foi mandado a impressora real.

## 0. Resumo em palavras simples

1. **Antes:** a tela mostrava bico, mesa, eixos, luz, ventiladores, velocidade, carregar e descarregar para toda
   Flashforge, e o agente respondia "feito" sem fazer nada. Só pausar/continuar/parar existiam de verdade.
2. **Agora o agente faz de verdade** o que a API local de cada modelo tem (tabela da seção 3) e diz a verdade quando
   não tem: "Não existe nesta impressora" (código `ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED`), "recusado" (com o motivo) ou
   "sem resposta" (com o prazo).
3. **A API da Flashforge responde "ok" a qualquer controle**, mesmo quando não faz nada. Por isso o agente confere no
   relatório da impressora (`/detail`) se a mudança apareceu: "feito" quando aparece, "aceitou mas não mostrou a
   mudança em 10 s" quando não aparece.
4. **Achados que já atrapalhavam clientes** (corrigidos no agente):
   - a impressora **pausada** aparecia como **livre** (a API escreve `pause`, o agente só lia `paused`);
   - a tela mostrava **câmera** em impressora sem câmera (o campo vem vazio e o agente tratava como câmera);
   - o envio para a AD5X mandava o mapa de cores com 2 campos; a documentação pede 5;
   - o envio não usava `Expect: 100-continue` (o Orca/curl e a biblioteca ff-api usam);
   - um `hasMatlStation` numérico (a documentação diz número 0/1) derrubava a leitura do estado;
   - o Raio X levava IP, MAC e códigos de registro da impressora para o site (agora saem antes).
5. **Para a tela usar isso** faltam pedidos em arquivos que não são deste agente (seção 6).

## 1. Fontes públicas (lidas em 21/12/2026)

| Fonte | O que dá | Versão lida |
|---|---|---|
| `github.com/Parallel-7/flashforge-api-docs` (`endpoints/*.yaml`) | rotas e campos tirados do firmware (5M 3.2.7, AD5X 1.1.7 e 1.2.1, Creator 5 1.9.2, Adventurer 3/4 TCP) | commit `7e3bc8b8d1` (20/11/2026) |
| Wiki do mesmo projeto (`flashforge-api-docs.wiki.git`): HTTP-REST-API, TCP-Protocol, Capability-Matrix, AD5X, AD5X-IFS-Material-Station, Error-Codes, Printer-PIDs, Adventurer-5M-Pro-Features | comportamento, códigos de erro, matriz por modelo | commit `885702f513` (14/11/2026) |
| `@ghosttypes/ff-api` 3.0.0 (npm, `dist/api/controls/JobControl.js`) | como o FlashForgeUI envia (`uploadFileAD5X`: 5 campos no mapa, `Expect: 100-continue`, `gcodeToolCnt`) | 3.0.0 |
| `Parallel-7/FlashForgeUI-Electron` (`AD5XBackend.ts`) | uso da ff-api para AD5X | commit `f055bac6ef` |
| Orca `src/slic3r/Utils/Flashforge.cpp` (neste repositório) | `uploadGcode` com cabeçalhos; nome de arquivo só ASCII; canal 8899 (`~M28`/`~M23`) para as antigas | base `f49ab70318` |

Os textos das fontes não foram copiados para o repositório; só nomes de comando e campos.

## 2. Registros reais (servidor, `filuna.sqlite3`, só leitura, sem e-mail/IP/série)

- `slc_diagnostico` com Flashforge: 15 × `tela:dispositivos.procurar`, 9 × `dispositivos.conectar_ip`, 2 × `impressao`,
  1 × `dispositivos.selecionar`.
  - **Envio recusado 2 vezes** (2.5.0-beta.225 e beta.232): `{"code":-1,"message":"Send file error"}` = "a impressora
    não conseguiu gravar o arquivo" [FONTE: Error-Codes]. Causa não comprovada. Hipóteses tratadas: nome do arquivo
    (hoje já sai ASCII da `FilunaImpressao`, e o agente garante de novo), mapa de cores fora do formato de 5 campos,
    falta do `Expect: 100-continue`. **[REAL]** para confirmar qual era.
  - Cadastro pelo IP: 5 × "informe o código de verificação", 3 × "não respondeu", 1 × IP digitado errado.
- `slc_dispositivo_erro`: nenhum registro da Flashforge.
- `slc_suporte_cmd`: `dispositivos.estado` de uma AD5X real mostra `controles` com os 11 botões padrão (a mentira de
  hoje), `camera: true` e 4 entradas na estação. O `camera: true` vem provavelmente do campo `cameraStreamUrl` vazio
  (a AD5X não tem câmera de fábrica [FONTE]); não dá para saber pelo registro se o cliente instalou uma.

## 3. Tabela de capacidades por modelo

Coluna "Comando exato" = o que o agente manda. HTTP = `POST /control` na 8898 com `serialNumber`, `checkCode` e
`payload`; TCP = sessão `~M601 S1` … `~M602` na 8899. "Prova" = fonte + laboratório.

### 3.1 AD5X (pid `0026`) — clientes reais

| Controle | Existe? | Comando exato | Prova | Precisa de impressora real? |
|---|---|---|---|---|
| bico | sim | `temperatureCtl_cmd {rightNozzle: v}` (0–265; 0 desliga); confere `rightTargetTemp` | [FONTE] HTTP-REST-API; [LAB] | sim (aquece de verdade) |
| mesa | sim | `temperatureCtl_cmd {platform: v}` (0–100); confere `platTargetTemp` | [FONTE]; [LAB] | sim |
| câmara | não | — | AD5X aberta, sem câmara [FONTE] | não |
| home | sim (todos os eixos juntos) | `homingCtrl_cmd` | [FONTE] AD5X (firmware 1.1.6+); [LAB] | sim |
| mover | sim, só parada | `moveCtrl_cmd {axis, delta}` (±100 mm) | [FONTE]; [LAB] | sim (sentido do Z) |
| extrudar / recuar | sim, só parada e bico ≥ 170 °C | `extrudeCtrl_cmd {axis:"e", delta: ±mm}` (1–50 mm) | [FONTE]; [LAB] | sim |
| carregar | sim (IFS), só parada | `ms_cmd {action:0, slot: entrada+1}`; recusa entrada vazia; confere `matlStationInfo.stateAction == 1` | [FONTE] AD5X-IFS; [LAB] | sim |
| descarregar | sim (IFS), só parada | `ms_cmd {action:1, slot: currentSlot}`; confere `stateAction == 2` | [FONTE]; [LAB] | sim (a fonte diz que precisa de bico quente; o agente não aquece sozinho) |
| luz | sim (só acende com fita de LED instalada) | `lightControl_cmd {status:"open"/"close"}`; confere `lightStatus` | [FONTE] Capability-Matrix (*); [LAB] | sim |
| ventilador (peça) | sim, só imprimindo | `printerCtl_cmd {coolingFan: 0–100}` (%); confere `coolingFanSpeed` | [FONTE] (escala %; "não verificado no hardware"); [LAB] | sim |
| ventilador_aux | não | — | sem campo nem comando [FONTE] | não |
| ventilador_caixa | não | — | AD5X sem câmara fechada [FONTE] | não |
| velocidade | sim, só imprimindo | `printerCtl_cmd {speed: 50/100/125/150}`; confere `printSpeedAdjust` | [FONTE]; [LAB] | sim |
| pausar / continuar / parar | sim | `jobCtl_cmd {jobID:"", action: pause/continue/cancel}`; confere `status` | [FONTE]; [LAB]; já usado em cliente real | não (já funcionava) |
| emergência | sim | TCP `~M112` | [FONTE] Capability-Matrix ("Yes" na AD5X); [LAB] | **sim** (Klipper pode exigir reinício) |
| pular peça | não | — | sem comando [FONTE] | não |
| arquivos | sim (leitura) | `POST /gcodeList` → `gcodeListDetail` (nome + tempo) | [FONTE]; [LAB] | não |
| câmera | não de fábrica | só aparece se `cameraStreamUrl` vier preenchido (câmera instalada) | [FONTE] | sim (câmera de terceiros) |
| enviar e imprimir | sim | `POST /uploadGcode` multipart, `Expect: 100-continue`, `printNow`, `useMatlStation`, `gcodeToolCnt`, `materialMappings` (Base64, 5 campos) | [FONTE] + ff-api; [LAB] | **sim** (o "Send file error" real) |
| IFS (estado das 4 entradas) | sim | `/detail.matlStationInfo` → unidade "ams" | [FONTE]; já usado | não |

### 3.2 Adventurer 5M (pid `0023`) e 5M Pro (pid `0024`)

| Controle | 5M | 5M Pro | Comando exato | Prova | Real? |
|---|---|---|---|---|---|
| bico / mesa | sim | sim | `temperatureCtl_cmd` (como a AD5X) | [FONTE] "5M-series applies platform and rightNozzle only"; [LAB] | sim |
| câmara | não | não (sem sensor de câmara) | — | [FONTE] | não |
| home | sim | sim | TCP `~G28` (ou `~G28 X Y`) | [FONTE] TCP-Protocol, Capability-Matrix; [LAB] | sim (o "ok" pode vir só no fim; prazo 40 s) |
| mover | sim | sim | TCP `~G91`, `~G1 X10 F3000` (Z: F600), `~G90` | [FONTE]; [LAB] | sim |
| extrudar / recuar | sim | sim | TCP `~G1 E±mm F300` (o firmware põe `G92 E0` antes) | [FONTE] TCP-Protocol; [LAB] | sim |
| carregar / descarregar | não | não | — | sem estação [FONTE] | não |
| luz | sim (LED de terceiros) | sim (de fábrica) | `lightControl_cmd` | [FONTE]; [LAB] | sim |
| ventilador | sim, só imprimindo | sim, só imprimindo | `printerCtl_cmd {coolingFan}` | [FONTE]; [LAB] | sim |
| ventilador_aux | não | não | — | — | não |
| ventilador_caixa | não | sim, só imprimindo | `printerCtl_cmd {chamberFan}` | [FONTE] (campo existe; ação "não verificada no hardware") | **sim** |
| filtragem (interna/externa) | aceita sem efeito | sim | `circulateCtl_cmd` — **não ligado** (a tela não tem esse botão) | [FONTE] | sim |
| velocidade | sim, só imprimindo | sim, só imprimindo | `printerCtl_cmd {speed}` (50–150 na 5M) | [FONTE]; [LAB] | sim |
| pausar / continuar / parar | sim | sim | `jobCtl_cmd` | [FONTE]; [LAB] | não |
| emergência | não ("só eco" na 5M) | não | — (use Parar) | [FONTE] TCP-Protocol | não |
| pular peça | não | não | — | — | não |
| arquivos | sim | sim | `/gcodeList` (só nomes) | [FONTE]; [LAB] | não |
| câmera | só com acessório | sim, 8080 `/?action=stream` | `streamCtrl_cmd {action}` + `cameraStreamUrl` | [FONTE] 5M-Pro-Features; [LAB] | sim |
| enviar e imprimir | sim | sim | `/uploadGcode` sem estação (`gcodeToolCnt: 0`, `materialMappings: W10=`) | [FONTE] + ff-api; [LAB] | sim |

### 3.3 Outros modelos do catálogo (só canal e o que dá)

| Modelo | Canal | O que o Filuna faz hoje |
|---|---|---|
| Creator 5 / 5 Pro (pid `0028`/`0029`) | só HTTP 8898 (sem 8899) | mesa, luz, ventilador e velocidade (imprimindo), pausar/continuar/parar, arquivos, envio. Bico é por cabeça (`nozzles[4]`) — **não feito**; sem eixos, sem carregar pela rede, `streamCtrl_cmd` não faz nada [FONTE: Creator-5-Series]. A impressora responde 0 a comandos que não tem. Envio com mapa só quando já imprime. |
| Adventurer 3 Series | só TCP 8899 (sem API HTTP) [FONTE: Printer-PIDs, Adventurer-3-Series] | **não conecta pelo agente** (ele precisa do `/detail`). O envio continua pelo `PrintHost` Flashforge do Orca (`~M28`/`~M23` na 8899). Controles ao vivo: não. |
| Guider 2S | só TCP 8899 (ARM antigo) [FONTE: Printer-PIDs] | igual à Adventurer 3. |
| Guider 3 Ultra | TCP 8899 presumido (ARM antigo; a fonte só tem o pid `0x001f`) | igual à Adventurer 3; **[REAL]** para confirmar se tem API 8898. |

## 4. O que mudou no agente

- `send_message_to_printer`: pedidos `{"filuna": {"command": tipo, ...}}` (os da tela do Filuna) passam por
  `traduzir()`; os no formato da Bambu (automáticos) continuam **ignorados em silêncio**, menos pausar/continuar/parar
  (botão "Controle local"). `{"filuna":{"command":"diagnostico"}}` (Raio X) também é silencioso.
  Assim se diferencia "veio da tela" de "automático": só a tela do Filuna manda `{"filuna": …}`
  (`GUI/FilunaDispositivos.cpp:2022`; a Autoverificação não usa a Flashforge, `GUI/FilunaDiagnostico.cpp:51`).
- Retornos: 0 = mandado; `ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED` (−7010) = não existe no modelo;
  `BAMBU_NETWORK_ERR_INVALID_HANDLE` = recusado antes de mandar (impressão em andamento, valor fora do limite, entrada
  vazia, bico frio); `BAMBU_NETWORK_ERR_CONNECT_FAILED` = a impressora recusou ou não respondeu.
- `FilunaFlashforgeAgent::resultado_de(dev_id)` → `{pedido, estado, motivo, em}`; estados `feito`, `aceito`,
  `conferindo`, `recusado`, `sem_resposta`, `sem_confirmacao`, `nao_existe`. O motivo é português simples.
- `controles_existentes(detail)` → lista por modelo para o cartão; `so_imprimindo()` → ventiladores e velocidade.
- Canal 8899 em segundo plano (o home pode demorar), uma sessão curta por pedido, com `M602` no fim (devolve o controle
  ao FlashPrint/tela). Se outro programa estiver com o controle: "Outro programa está com o controle da impressora".
- Todos os pedidos de rede têm prazo (antes a leitura HTTP não tinha prazo de verdade).
- Envio: `Expect: 100-continue`, nome só ASCII, mapa de 5 campos (cor e material da entrada; o G-code já sai com a
  ferramenta = entrada), `gcodeToolCnt` 0 sem estação, recusa explicada ("ocupada", "não conseguiu gravar"…).
- Estado: `pause` = pausada; câmera só com endereço; ajustes reais (ventilador %, velocidade) em `Filuna::set_ajustes`;
  arquivos em `Filuna::set_arquivos`; Raio X sem `ipAddr`, `macAddr`, `flashRegisterCode`, `polarRegisterCode`,
  `cameraStreamUrl`, `printFileThumbUrl`, `location`.
- Registro do programa: só "controle <tipo> -> <estado>"; série, código de verificação e IP não entram (teste prova).
- Nada se mexe ou aquece sozinho: só pedido explícito da tela.

## 5. Testes

- `tests/slic3rutils/test_filuna_flashforge_controles.cpp` (9 casos, entra no `slic3rutils_tests`): tradução por
  modelo, lista por modelo, estado/câmera/mapa/nome/dados pessoais, e três de ponta a ponta com uma Flashforge falsa
  dentro do teste (HTTP + 8899): luz "feito", mesa "sem confirmação", câmara "não existe", ventilador parado
  "recusado", pedido automático em silêncio, pausar pelo formato da Bambu, arquivos, registro sem série/código;
  5M mover pela 8899 (`M601 S1`, `G91`, `G1 Y5 F3000`, `G90`, `M602`); envio AD5X (`Expect`, nome ASCII, 5 campos).
  Um caso escondido `[.lab]` roda tudo contra a falsa em Python.
- Laboratório: `flashforge_falsa.py` (5m, 5mpro, ad5x, creator5; segue as fontes), `compilar.sh` (só o agente + o
  teste), `rodar_lab.sh` (todos os controles, parada e imprimindo, nos 4 modelos; registro em `reg-*.jsonl`).
  Também provado: "Control failed" (outro programa com a 8899) vira "recusado" com o motivo; porta fechada não trava.
- **Não testado:** nada em impressora real; o programa inteiro não foi compilado; a tela não foi aberta.

## 6. Pedidos para arquivos compartilhados (não mexi neles)

1. **`GUI/FilunaDispositivos.cpp` — cartão por modelo** (ou `Utils/FilunaControles.hpp` da E1). Em `card()`, para
   `filuna_flashforge_lan`, trocar a lista fixa pela do agente:
   ```cpp
   if (o->printer_agent_id == "filuna_flashforge_lan") {
       const json det = json::parse(Filuna::bruto(o->get_dev_id()), nullptr, false); // /detail sem dados pessoais
       std::vector<std::string> ctl = FilunaFlashforgeAgent::controles_existentes(det.is_object() ? det : json::object());
       // ventiladores e velocidade só imprimindo: vão para controles_impressao (mesma regra do SO_IMPRIMINDO)
   }
   ```
   e em `controle()` aceitar para a Flashforge a mesma lista (hoje ela cai no padrão e manda G-code da Bambu, que o
   agente ignora). Enquanto isso não entrar, a E1 deve esconder os botões (como planejado).
2. **`GUI/FilunaDispositivos.cpp` — resposta real em `controle()`**, depois do `publish_json`:
   ```cpp
   if (o->printer_agent_id == "filuna_flashforge_lan") {
       const auto res = FilunaFlashforgeAgent::resultado_de(o->get_dev_id());
       if (r == ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED) return {{"erro", res.motivo}, {"nao_existe", true}};
       if (r != 0) return {{"erro", res.motivo.empty() ? "A impressora não aceitou o comando." : res.motivo}};
       return {{"ok", true}, {"estado", res.estado}, {"motivo", res.motivo}};
   }
   ```
   e a tela (E3) perguntar de novo em 1–2 s enquanto `estado == "conferindo"` (sugestão: rota
   `dispositivos.resultado` → `resultado_de(dev_id)`).
3. **`SO_IMPRIMINDO`**: `{"filuna_flashforge_lan", {"ventilador", "ventilador_caixa", "velocidade"}}`.
4. **Janela do Orca "controle não suportado"**: o `publish_json` abre `show_unsupported_dlg` com −7010
   (`GUI/DeviceManager.cpp:2869`). Com o item 1 a tela não oferece o que não existe; se mesmo assim chegar, pedir que
   `controle()` confira `controles_existentes` **antes** de publicar.
5. **E4 (Extrudar/Recuar)**: o agente já entende `{"command":"extrudar"|"recuar","distancia":mm}` (1–50 mm, bico
   ≥ 170 °C, impressora parada). Falta o botão e a confirmação.
6. **Câmera da 5M Pro**: `{"command":"camera","ligar":true}` liga o vídeo (`streamCtrl_cmd`); o endereço vem em
   `ipcam.rtsp_url` (MJPEG `http://<ip>:8080/?action=stream`). Para a E5 (tipo pelo endereço): é MJPEG.
7. **Plano `FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md` §3.2 e §9 item 7**: coluna Flashforge pode trocar os "?" pela
   seção 3 deste documento.

## 7. O que só a impressora real confirma (com alguém presente)

1. AD5X: o envio que dava "Send file error" agora passa? (com e sem cores; nome comprido).
2. AD5X: `homingCtrl_cmd`, `moveCtrl_cmd` (sentido do Z), `extrudeCtrl_cmd`, `ms_cmd` carregar/descarregar (o
   descarregar precisa de bico quente?), `~M112` (precisa reiniciar?).
3. 5M/5M Pro: o `~G28` responde na hora ou só no fim? `~G91`/`~G1`/`~G90` movem como esperado? O `~M601` atrapalha a
   tela da impressora enquanto está aberto?
4. Todos: ventiladores em % e só imprimindo; velocidade (`printSpeedAdjust` muda?); a luz com/sem LED instalado.
5. 5M Pro: `chamberFan` mexe no ventilador da câmara? `streamCtrl_cmd` liga/desliga o vídeo?
6. Guider 3 Ultra: tem API 8898 ou só 8899?
