# Elegoo pelo SDCP (Centauri Carbon 1 e Centauri) — agente `filuna_elegoo_sdcp`

Ramo `filuna/2.5.120-elegoo-cc1`. Arquivos: `src/slic3r/Utils/FilunaElegooSDCPAgent.{hpp,cpp}`,
`tests/slic3rutils/test_filuna_sdcp_cc1.cpp`, laboratório `/root/trabalho/lab-120-elegoo-cc1/`.

## 1. Modelos Elegoo do catálogo do Filuna (18) e por onde cada um conversa

| Modelo | Como conversa | Agente certo | O que o Filuna faz hoje |
|---|---|---|---|
| Centauri Carbon | SDCP V3 (WebSocket 3030) | `filuna_elegoo_sdcp` | certo |
| Centauri | SDCP V3 (mesma regra do ElegooLink do Orca: `Utils/ElegooLink.cpp:136-146`) [SUPOSIÇÃO: não testado em impressora] | `filuna_elegoo_sdcp` | certo |
| Centauri Carbon 2 | MQTT (CC2) | `filuna_elegoo_cc2` | certo |
| Centauri 2 | MQTT (CC2): o ElegooLink do Orca trata todo "Elegoo Centauri…2" como CC2 (`ElegooLink.cpp:141-143`) | `filuna_elegoo_cc2` | **errado**: vai para o SDCP (`GUI/FilunaDispositivos.cpp:752` só olha "Carbon 2"/"CC2") |
| Neptune 4, 4 Pro, 4 Plus, 4 Max, OrangeStorm Giga | Klipper + Moonraker (o ElegooLink do Orca manda pelo caminho OctoPrint/Moonraker, `ElegooLink.cpp:465-468`) | `moonraker` | **errado**: vão para o SDCP (`GUI/FilunaDispositivos.cpp:751-753`), que não conversa com elas |
| Neptune, Neptune 2, 2D, 2S, 3, 3 Pro, 3 Plus, 3 Max, X | Marlin sem rede | — | não conecta pela rede |

Pedido 1 (abaixo) corrige as duas linhas erradas.

## 2. Tabela de capacidades da CC1 (SDCP)

Fontes (lidas em 21/12/2026):
- **[S]** SDCP V3.0.0 oficial: https://github.com/cbd-tech/SDCP-Smart-Device-Control-Protocol-V3.0.0
- **[E]** SDK oficial Elegoo-Link, adaptador `elegoo_fdm_cc` (commit `ec2d2269`): https://github.com/elegooofficial/Elegoo-Link
  `src/lan/adapters/elegoo_fdm_cc/elegoo_fdm_cc_message_adapter.cpp` — formato do pedido em `convertRequest`; **a
  própria Elegoo deixa 401, 402 e 403 comentados** na tabela `COMMAND_MAPPING_TABLE` (linhas 983-988).
- **[P]** pycentauri `docs/PROTOCOL.md` (testado na CC1, firmware V1.1.46 e OpenCentauri V0.3.0-o):
  https://github.com/bjan/pycentauri/blob/main/docs/PROTOCOL.md
- **[H]** elegoo-homeassistant (commit `88847ec3`): https://github.com/danielcherubini/elegoo-homeassistant
  (`websocket/client.py`, `sdcp/const.py`, `light.py`)
- **[O]** OpenCentauri: https://docs.opencentauri.cc/software/api
- **[L]** teste com a CC1 FALSA do laboratório (seção 4)

**Aviso que manda em tudo [P]:** na CC1, Cmd desconhecido ou pedido com formato errado derruba o programa da
impressora (portas 80, 3030 e 3031 caem) e **mata a impressão em andamento**. Por isso só sai o que tem prova pública
do formato; o resto devolve "não existe" sem mandar nada.

| Controle | Existe? | Cmd / campo exato | Prova | Precisa de impressora real? |
|---|---|---|---|---|
| bico | ✔ | 403 `{"TempTargetNozzle": n}` (0-320) | [E] `convertRequest` SET_TEMPERATURE; [P] "Ack=0; heaters engage" (V1.1.46); [H] `set_target_nozzle_temp`; [L] | Sim: confirmar que aquece **parada** (a [P] não diz se testou parada) |
| mesa | ✔ | 403 `{"TempTargetHotbed": n}` (0-110) | [E][P][H][L] | Sim (idem) |
| câmara | ✘ | — (existe `TempTargetBox` no SDCP, mas a CC1 não tem aquecedor de câmara) | [E] lê `TempOfBox`; hardware sem aquecedor | Não |
| home | ✘ por ora | 402 `{"Axis":"XYZ"}` existe só no SDK, desligado pela Elegoo; [H] marca como "Centauri Carbon 2"; [P] "untested" | [E] linha 983; [H] `sdcp/const.py` | **Sim**: testar 402 parada, com alguém presente, antes de liberar |
| mover | ✘ por ora | 401 `{"Axis":"X","Step":mm}` — idem | [E] linha 984; [P] untested | **Sim** (idem) |
| extrudar / recuar | ✘ | não existe Cmd de extrusão no SDCP | [S][E][P] | Não |
| carregar / descarregar | ✘ | 1024/1025 aparecem só comentados no SDK, **sem formato** | [E] linhas 998-999; [P] "payload not defined" | Sim, se a Elegoo publicar o formato |
| luz | ✔ | 403 `{"LightStatus":{"SecondLight":0/1,"RgbLight":[r,g,b]}}` | [H] `light.py:114/137` (integração usada na CC1 de fábrica); [P] confirmado em V0.3.0-o; [L] | Sim: confirmar no firmware de fábrica |
| ventilador (peça) | ✔ | 403 `{"TargetFanSpeed":{"ModelFan":0-100}}` | [E][P] "fans respond within about 1 s"; [H]; [L] | Sim (confirmação final) |
| ventilador_aux | ✔ | 403 `{"TargetFanSpeed":{"AuxiliaryFan":0-100}}` | [E][P][H][L] | Sim |
| ventilador_caixa | ✔ | 403 `{"TargetFanSpeed":{"BoxFan":0-100}}` | [E][P][H][L] | Sim |
| velocidade | ✔ só imprimindo | 403 `{"PrintSpeedPct": 50/100/130/160}` (tela 0..3) | [P] "only take effect while a print is actively running"; [E] leitura 100/130/160; [L] | Sim |
| pausar | ✔ | 129 `{}` | [S]; [L] | Sim: texto da recusa (Ack ≠ 0) não é documentado |
| continuar | ✔ | 131 `{}` | [S]; [L] | Sim (idem) |
| parar | ✔ | 130 `{}` | [S]; [L] | Sim (idem) |
| emergência | ✘ | não existe no SDCP | [S][E] | Não |
| pular peça | ✘ | não existe no SDCP | [S][E] | Não |
| arquivos | ✔ | 258 `{"Url":"/local"}` → `FileList[] {name,type}` | [S]; [P] testado (pedido vazio derruba); [L] | Sim |
| câmera | ✔ | 386 `{"Enable":1}` → `VideoUrl` (MJPEG `http://IP:3031/video`) | [S] Ack 0-3; [O] exemplo do `VideoUrl`; [P] porta 3031 `/video`; [H] `camera.py`; [L] | Sim: abrir a imagem no cartão |
| enviar_e_imprimir | ✔ | HTTP `POST /uploadFile/upload` em pedaços de 1 MB (`S-File-MD5`,`Check`,`Offset`,`Uuid`,`TotalSize`,`File`) + 128 `{"Filename":"/local/x","StartLayer":0,"Calibration_switch","PrintPlatformType","Tlp_Switch"}`, Ack 0-7 | [S]; `Utils/ElegooLink.cpp:1095-1210` (Orca); [E]; [L] | Sim |

Estado lido (relatório `sdcp/status`): `TempOfNozzle/TempTargetNozzle`, `TempOfHotbed/TempTargetHotbed`, `TempOfBox`,
`CurrentFanSpeed{ModelFan,AuxiliaryFan,BoxFan}` (0-100), `LightStatus.SecondLight`, `PrintInfo{Status,Progress,
CurrentLayer,TotalLayer,CurrentTicks,TotalTicks,Filename,ErrorNumber,PrintSpeedPct}` [E][O].

## 3. O que mudou no agente

- **Resposta real.** Todo pedido leva `RequestID`; a resposta (`sdcp/response/<id>`, `Data.Data.Ack`) é entregue a
  quem espera pelo mesmo `RequestID` (sem `RequestID` na resposta: o pedido mais antigo do mesmo Cmd, como o SDK da
  Elegoo). Prazo: 3 s nos controles e em pausar/continuar/parar; 30 s no iniciar (o mesmo do ElegooLink do Orca).
  Resultado: feito → 0; recusou → `BAMBU_NETWORK_ERR_INVALID_RESULT` (-19); sem resposta → `BAMBU_NETWORK_ERR_TIMEOUT`
  (-17); sem conexão → `BAMBU_NETWORK_ERR_CONNECT_FAILED`; não existe → `ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED`.
  Motivo em português simples em `ultimo_resultado()` e `FilunaElegooSDCPAgent::resultado_de(dev_id)`
  (`{"pedido","ok","motivo","em"}`), sem número de código.
- **Comando da tela × automático.** Pedido da tela chega como `{"filuna":{"command":…}}` (é o caminho de
  `controle()` para agentes que estão na lista de controles; ver Pedido 2). Esses recebem a resposta real, inclusive
  "não existe". Comando automático do programa no formato Bambu (`gcode_line`, `ledctrl`, …) continua ignorado em
  silêncio — era isso que devolvia sucesso falso aos botões padrão; com o Pedido 2 os botões não passam mais por ali.
- **Velocidade parada:** recusada antes de sair ("Esta impressora só aceita este ajuste durante uma impressão.").
- **Câmera:** 386 uma vez por conexão; `VideoUrl` só se for `http://` no **mesmo IP** da impressora; vai para a guarda
  `Filuna::set_camera_url` e não para registro nem diagnóstico.
- **Arquivos:** 258 só quando a tela pede; lista (até 20, sem pastas) em `Filuna::set_arquivos`.
- **Estado:** ventiladores e velocidade lidos vão para `Filuna::set_ajustes`; luz (`lights_report`), câmara
  (`chamber_temper`) e ventiladores (`cooling_fan_speed`/`big_fan1_speed`/`big_fan2_speed`) no relatório do motor.
- **Dados sensíveis:** o registro não leva mais o IP ao religar; o Raio X recebe os atributos **sem** `MainboardIP`,
  `MainboardID`, `MainboardMAC`, `SerialNumber`. (O `dev_id` da CC1 continua sendo o MainboardID — é a chave da
  impressora no programa todo; quem filtra o que vai ao site é a E1b.)

## 4. Laboratório (sem impressora)

`/root/trabalho/lab-120-elegoo-cc1/`:
- `cc1_falsa.py` — CC1 FALSA só com biblioteca padrão: WebSocket `/websocket` + `POST /uploadFile/upload` na mesma
  porta, descoberta UDP, Ack com `RequestID`, relatório de estado e atributos. Marca "derrubou" quando recebe o que
  derruba a CC1 real (Cmd desconhecido, 403 com campo errado, 258 sem `Url`). **Simulado** (a conferir na real): 129
  parada responde Ack 1; 131 não responde; 130 responde sem `RequestID`.
- `prova_falsa_derruba.py` — prova que a falsa marca 401, 403 errado e 258 vazio como "derrubou".
- `compilar-teste.sh` — compila só o agente + o teste (Catch2) com os comandos da pasta teste-fisico.
- `rodar-testes.sh` — liga a falsa em 127.0.0.1, roda o teste, desliga.

## 5. Precisa de impressora real (com alguém presente)

1. 403 bico/mesa **parada** aquece? (e desligar com 0).
2. 403 luz no firmware de fábrica (V1.1.x) com `SecondLight` + `RgbLight`.
3. 403 ventiladores parada e imprimindo; 403 `PrintSpeedPct` imprimindo.
4. Textos/valores de Ack ≠ 0 para 129/130/131 (ex.: pausar parada) e se a CC1 ecoa o `RequestID`.
5. 386: o `VideoUrl` vem com `http://`? A imagem abre no cartão? Duas telas abertas (limite de vídeo, Ack 1)?
6. 402/401 (home/mover): só depois de testados um a um, parada, com o firmware atual — até lá ficam "não existe".
7. Centauri (não Carbon): confirmar que fala SDCP como a CC1.

## 6. Pedidos para arquivos compartilhados (não mexi)

### Pedido 1 — `src/slic3r/GUI/FilunaDispositivos.cpp`, `agente_da_marca` (linhas 749-756)

Trocar o bloco da Elegoo por (mesma regra do `classify_printer_model` do ElegooLink do Orca):

```cpp
    if (id == "elegoo") {
        // Centauri que termina em 2 (Centauri 2, Centauri Carbon 2) = CC2 (MQTT); outra Centauri = SDCP;
        // Neptune 4 / OrangeStorm Giga = Klipper/Moonraker; Neptune 1/2/3/X = Marlin sem rede.
        std::string m = modelo;
        while (!m.empty() && std::isspace((unsigned char) m.back()))
            m.pop_back();
        if (m.find("CC2") != std::string::npos || (m.find("Centauri") != std::string::npos && !m.empty() && m.back() == '2'))
            return "filuna_elegoo_cc2";
        if (m.find("Centauri") != std::string::npos)
            return "filuna_elegoo_sdcp";
        if (m.find("Neptune 4") != std::string::npos || m.find("OrangeStorm") != std::string::npos)
            return "moonraker";
        return "orca"; // sem rede
    }
```

Atenção (achado, fora do meu escopo): `cfg->set("filuna_agente_" + vid, agente)` (`FilunaDispositivos.cpp:887` e `:970`) grava
**um agente por fabricante**; um cliente com CC1 e Neptune 4 ao mesmo tempo fica com o agente da última instalada.

### Pedido 2 — `src/slic3r/Utils/FilunaControles.hpp` (ou `CONTROLES`/`SO_IMPRIMINDO` em `FilunaDispositivos.cpp:117-127`)

Quando a E1 estiver no ar, a CC1 sai da lista vazia para:

```cpp
    {"filuna_elegoo_sdcp", {"bico", "mesa", "luz", "ventilador", "ventilador_aux", "ventilador_caixa", "velocidade", "arquivos"}},
```

e em "só imprimindo": `{"filuna_elegoo_sdcp", {"velocidade"}}`. Fica em "Não existe nesta impressora": home, mover,
carregar, descarregar. Com isso os botões passam a sair como `{"filuna": …}` e recebem a resposta real.

### Pedido 3 — `src/slic3r/GUI/FilunaDispositivos.cpp`, `controle()` (linhas 2023-2025, o `if (r != 0)` da linha 2023): mostrar o motivo

```cpp
    if (r != 0) {
        if (o->printer_agent_id == "filuna_elegoo_sdcp") { // motivo em português simples, sem número
            const json u = FilunaElegooSDCPAgent::resultado_de(o->get_dev_id());
            if (!u.value("motivo", std::string()).empty())
                return {{"erro", u["motivo"]}, {"nao_existe", r == ORCA_NETWORK_ERR_CMD_NOT_SUPPORTED}};
        }
        return {{"erro", "A impressora não aceitou o comando (" + std::to_string(r) + ")."}};
    }
```

(com `#include "slic3r/Utils/FilunaElegooSDCPAgent.hpp"`). Na E3 isso migra para `FilunaResultados.hpp`.

### Aviso para a E3

`controle()` roda na linha da tela: com a CC1 o pedido espera a resposta até 3 s (só chega a 3 s se a impressora não
responder). A E3 (controle assíncrono) tira essa espera da linha da tela.
