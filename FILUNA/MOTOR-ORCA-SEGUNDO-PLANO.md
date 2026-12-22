# Motor de impressoras do Orca em segundo plano, tela única do Filuna

Versão do documento: 21/12/2026, revisão 4 (revisão 3 + "juntar a tela" da 2.5.120: pedidos das marcas aplicados nos
arquivos compartilhados, seções 13 e 14) · ramos `filuna/2.5.120-motor-orca` e `filuna/2.5.120-junta-tela` · plano lido
no HEAD `7a49eb7172` (2.5.119). As seções 1 a 11 descrevem e planejam; o que foi programado está nas seções 12 a 14. Nada
foi compilado como programa inteiro e nenhuma impressora real recebeu comando.

**Decisão do dono (Anderson):** "não vamos ter o painel nativo do Orca; ele vai abrir em 2º plano e o Filuna coletar os
controles, câmera, tudo". O cliente nunca vê a aba do Orca. A tela única do Filuna (`dispositivo.html`, servida por
`FilunaDispositivos.cpp`) lê o estado e manda os comandos pelos mesmos caminhos que o motor do Orca usa.

Marcas usadas no texto:

- **[PROVADO]** = conferido lendo o código no HEAD acima, com `arquivo:linha`.
- **[SUPOSIÇÃO]** = sem prova no código; precisa de teste (muitas vezes na impressora real).
- **[INFORMADO]** = dado que veio do coordenador e que não reconferi.

Caminhos curtos: `GUI/` = `src/slic3r/GUI/`, `Utils/` = `src/slic3r/Utils/`, `web/` = `resources/web/filuna/`.

A seção 10 ("Revisão de 21/12: o que mudou") lista cada ponto dos revisores, o que aceitei e o que recusei. A seção 11
registra as decisões do dono.

---

## 0. Resumo para o Anderson (em palavras simples)

1. **O motor do Orca já roda escondido hoje.** A opção "Use printer agents instead of print hosts" não liga o motor;
   ela só muda telas. **Ela fica sempre desligada.** As mudanças deste plano ficam atrás de uma chave nova do Filuna,
   `motor_unico` (das chaves que o servidor liga por conta/canal): **desligada na versão estável, ligada só no beta**.
2. **Comandar qualquer impressora ligada, sem "abrir o cartão".** O Filuna já tem uma conexão própria para cada
   impressora que não é a ativa. O plano usa essas conexões, sem trocar o perfil da Preparação. Isso vem **depois** dos
   botões honestos, da resposta real e da trava da U1 (ordem nova, seção 7).
3. **A tela para de mentir — é a primeira coisa a programar.** Flashforge, PrusaLink e Elegoo Centauri Carbon (1ª
   geração) mostram hoje botões de bico, mesa, eixos, luz, ventilador e carregar que não fazem nada, e a tela diz
   "Comando enviado". Esses botões saem e a tela diz "Não existe nesta impressora".
4. **Antes da câmera da Kobra X, limpar o que vai ao site.** O Raio X, a Autoverificação, o diagnóstico, o Detetive e os
   registros levam hoje endereço IP e endereço da câmera. A leitura do endereço de vídeo da Kobra X está **aprovada** por
   você (21/12), com o token escondido; ela entra depois dessa limpeza. A sincronização da conta **continua** levando
   IP, código de acesso e `conexao_json` de propósito (decisão sua de 21/12: trocar de PC e tudo conecta sozinho); só o
   token do vídeo da Kobra X fica fora dela (seções 5.4 e 11).
5. **A trava da U1 não vale hoje no caminho da Farm** (Farm manda para a U1 pelo agente, sem conferir). A trava passa a
   ser uma função só, usada em todos os caminhos, **sem depender da chave nova**. O teste não vai exigir que os G-codes
   oficiais "passem" (um oficial da Snapmaker tem colisão real); vai mostrar o motivo de cada alarme linha a linha e
   provar que a trava pega colisões fabricadas.

Botões que mexem eixo, extrusor ou aquecedor passam a pedir confirmação com o nome da impressora (a tela já promete
"Nada é feito sem você confirmar", `web/dispositivo.html:519`, mas hoje bico/mesa/mover/home/carregar saem no clique).

---

## 1. O que a opção `use_printer_agents` liga, e o que é só tela (pergunta 1)

### 1.1 A opção

- Começa desligada: `src/libslic3r/AppConfig.cpp:754-758`; caixa em `GUI/Preferences.cpp:2524-2529`; ao mudar, só
  refaz as listas de perfis (`GUI/Preferences.cpp:1228-1234`) **[PROVADO]**.

### 1.2 O motor NÃO depende da opção [PROVADO]

| Peça do motor | Onde | Olha a opção? |
|---|---|---|
| `DeviceManager` (lista de impressoras, a "selecionada") | `GUI/GUI_App.cpp:4358-4361` | Não |
| Relógio da selecionada (`DeviceManagerRefresher`) | `GUI/DeviceCore/DevManager.cpp:78-83`, `:1295-1336` | Não |
| Agente da marca (troca ao mudar o perfil) | `GUI/Tab.cpp:2823-2825` → `GUI/GUI_App.cpp:4540-4617` | Não |
| Qual agente usar (`filuna_agente_<Vendor>`, `bbl`, `orca`) | `GUI/GUI_App.cpp:4518-4533` | Não |
| Conectar a selecionada | `GUI/DeviceManager.cpp:2690-2752` (Filuna: em linha separada, uma por vez, `:2733-2747`) | Não |
| Escolher a máquina sem o painel do Orca | `GUI/GUI_App.cpp:4655-4664` (sem `MonitorPanel`, usa `set_selected_machine`) | Não |
| Comandos `MachineObject::command_*` → agente | `GUI/DeviceManager.cpp:1550-2044`, funil `publish_json` `:2850-2874` | Não |
| Câmera, erros, ajustes, arquivos por impressora | `Utils/FilunaCameraUrls.hpp:22-45` e seguintes | Não |
| Conexões das outras impressoras (Filuna) | `GUI/FilunaAoVivo.cpp:147-206`, `:235-316` | Não |

O painel do Orca (`StatusPanel`) é só tela: lê o `MachineObject` e chama os mesmos `command_*` (extrusão em
`GUI/StatusPanel.cpp:4268-4297`). Não é preciso criar o painel, nem escondido.

### 1.3 O que a opção muda (tudo tela ou caminho de envio) [PROVADO]

| Com a opção LIGADA | Onde |
|---|---|
| Insere a aba "Printer panel" nativa, "Multi-device", "Calibração" e a aba web extra | `GUI/MainFrame.cpp:2087-2154` |
| Imprimir de perfis **não Bambu** abre a janela do Orca (`SelectMachineDialog`) | `GUI/Plater.cpp:4758-4762`, `:15542-15546`, `:15692-15696`; atalho `GUI/MainFrame.cpp:1143-1150` |
| Esconde o botão "conectar impressora física" | `GUI/Plater.cpp:4736-4738` |
| Ações de impressão para não Bambu | `GUI/MainFrame.cpp:2748-2775` |
| `jump_to_monitor` e o fim do envio vão para o Dispositivo do Filuna | `GUI/MainFrame.cpp:5085-5094`, `GUI/Plater.cpp:23280-23299` |
| Diálogo de impressora física | `GUI/PhysicalPrinterDialog.cpp:674` |

**Perfil Bambu já usa a janela do Orca hoje, com a opção desligada** [PROVADO]: perfil Bambu sem "usar host" ⇒
`use_bbl_network()` (`src/libslic3r/PresetBundle.cpp:1064-1069`) ⇒ o botão vira "Imprimir placa"
(`GUI/Plater.cpp:4727-4735`), e Imprimir, Imprimir todas e Ctrl+P abrem `SelectMachineDialog`
(`GUI/Plater.cpp:15542-15544`, `:15692`, `GUI/MainFrame.cpp:1147-1148`); a lista de ações não tem "Enviar G-code"
(`GUI/MainFrame.cpp:2754`, `:2778-2790`). O desvio do Filuna (`agente_filuna()` → `FilunaImpressao::imprimir`,
`GUI/Plater.cpp:4766-4767`, `:22974-22979`) fica no ramo **não Bambu** e nunca é alcançado para a Bambu. Ou seja: a
Bambu LAN do Filuna imprime pela janela do Orca, que chama o agente `filuna_bambu_lan` pelo `PrintJob`.

As abas do Orca ficam sem botão na barra do Filuna (`GUI/MainFrame.cpp:2241-2246`); a página "Printer panel" existe
mesmo com a opção desligada (nativa para perfil Bambu, web para os outros: `GUI/MainFrame.cpp:2156-2205`).

### 1.4 Por que NÃO ligar a opção [PROVADO]

- Klipper/U1 e qualquer perfil sem agente `filuna_` passariam a abrir a janela do Orca ao imprimir
  (`GUI/Plater.cpp:15542-15546`, `GUI/MainFrame.cpp:1147-1148`).
- Criaria abas extras que depois teriam de ser escondidas. Nada no motor melhora.

### 1.5 Janelas e pulos para a aba do Orca que existem com a opção desligada [PROVADO]

O modo `motor_unico` cala as janelas (virando aviso visível no cartão do Filuna, nunca sumindo) e troca todo pulo para
a aba do Orca pelo Dispositivo do Filuna.

| O que aparece | Quando | Onde |
|---|---|---|
| Janela "This control is not supported on this printer." | Agente responde -7010/-7020 | `GUI/DeviceManager.cpp:2869-2871`, `:6163-6169`; janela `:4792-4825` |
| Janela "only be resumed on printer" (laser) | Continuar com trabalho a laser | `GUI/DeviceManager.cpp:1728-1734` (vira aviso no cartão, seção 4) |
| Janela "Incorrect password" / "Connect … failed!" | Falha de conexão da selecionada (o ramo "-1" vem ANTES do ramo `filuna_`) | `GUI/GUI_App.cpp:2557-2588` |
| `DeviceErrorDialog` (erro de comando da Bambu) | Bambu responde `err_code` | `GUI/DeviceManager.cpp:3429-3437` → `:6107-6120` |
| Aviso de barra "Failed to start print job" (não é janela) | Bambu responde `project_file` FAIL | `GUI/DeviceManager.cpp:4204-4214` (vira aviso no cartão também) |
| **Pulo** `jump_to_monitor` → seleciona a aba do Orca e **cria o painel** (`MonitorPanel::ensure`) | chamado por `GUI/SelectMachine.cpp:3592`, `GUI/SelectMachinePop.cpp:303`, `:314`, `:321`, `:604`, `:615`, `:785`, `GUI/DeviceErrorDialog.cpp:592`, `:643`, `GUI/MultiMachineManagerPage.cpp:53` | `GUI/MainFrame.cpp:5085-5094` (o desvio só vale com `use_printer_agents`) |
| **Pulo** depois do envio pela janela do Orca | fim do `PrintJob` | `GUI/Plater.cpp:23280-23299` (desvio só com `use_printer_agents`) |
| **Pulo** "Device Page" | sincronizar filamentos sem impressora / sem AMS | `GUI/Plater.cpp:24428-24457` (chamado em `:3139`, `:7398`, `:7403`, `:7418`) |
| **Pulo** atalho "Ir para Dispositivo" | teclado | `GUI/MainFrame.cpp:1103-1105` |
| Página web do Mainsail/Fluidd carregada escondida | perfil não Bambu com endereço de impressora | `GUI/Plater.cpp:4769-4772` (com `motor_unico`, não carregar) |

Aviso "plug-in de rede não detectado": já retirado (`GUI/Plater.cpp:15629-15635`). Plug-in fechado `bbl`: fora.

---

## 2. Uma impressora por vez? (pergunta 2)

### 2.1 O que o Orca faz [PROVADO]

- Uma só selecionada; trocar desconecta a anterior (`GUI/DeviceCore/DevManager.cpp:745-758`).
- Um agente guardado **por tipo** (`Utils/NetworkAgentFactory.cpp:150-181`); a interface fala em "the active LAN printer
  connection" (`Utils/IPrinterAgent.hpp:214-222`).
- Abrir o cartão troca marca, **perfil da Preparação** e agente (`GUI/FilunaDispositivos.cpp:950-978`, `:1885-1907`;
  `GUI/DeviceCore/DevManager.cpp:713-737`).
- `controle()`/`comando()` só aceitam a selecionada (`GUI/FilunaDispositivos.cpp:1910-1917`, `:1934-1941`); a tela só
  mostra controles e câmera da ativa (`web/dispositivo.html:451`, `:493-494`).

### 2.2 Por que aparece "Abra o cartão…" (9 de 14 erros [INFORMADO])

[PROVADO] A seleção é apagada quando a conexão falha ou cai (`GUI/GUI_App.cpp:2557-2561`, `:2589-2590`) e quando a
máquina some da lista (`GUI/DeviceCore/DevManager.cpp:1308-1313`). [SUPOSIÇÃO] É a causa da maioria; confirmar nos
registros (`set_selected_machine=`, `local connect result`).

**2.5.121:** a impressora do cartão continua lembrada quando cai e volta sozinha quando o acompanhamento a vê ligada;
a resposta deixa de ser "Abra o cartão…" para ela (`FILUNA/CORRECAO-2.5.121-BAMBU-RESPOSTA-E-SELECAO.md`).

### 2.3 O que o Filuna já tem: uma conexão por impressora [PROVADO]

`FilunaAoVivo` cria um agente novo por impressora não ativa (`GUI/FilunaAoVivo.cpp:147-151`), reconecta
(`:235-316`), solta quando ela vira a ativa (`:356-365`) e expõe `enviar` (`:481-492`), `comando` (`:494-519`) e
`imprimir` (`:464-479`), já usados pela Farm (`GUI/FilunaImpressao.cpp:1643-1666`), pelo ajuste assistido
(`:2745-2777`) e pelo Raio X (`GUI/FilunaDiagnostico.cpp:93`). Não vale para `bbl`.

Dois problemas na troca [PROVADO]:

- `desligar()` solta o agente numa linha separada e **não espera** (`GUI/FilunaAoVivo.cpp:98-107`).
- `FilunaAoVivo::ativa()` só é chamada pela tela (`GUI/FilunaDispositivos.cpp:1013`, `:1701`, `:1897`); a troca pelo
  perfil (`GUI/Tab.cpp:2823`) e a troca de marca dentro de `set_selected_machine`
  (`GUI/DeviceCore/DevManager.cpp:713-737`) selecionam **sem** avisar o FilunaAoVivo. Resultado possível: duas
  conexões ao mesmo aparelho por alguns segundos (na Bambu, mais o repasse da câmera na porta 6000).

### 2.4 Desenho: Despachante por impressora (etapa E2)

Arquivo novo `GUI/FilunaDespacho.{hpp,cpp}`. Uma função que a tela usa para tudo:

```
alvo(dev_id):
  1. é a selecionada e está conectada  → MachineObject (procurado de novo a cada chamada pelo dev_id; nunca guardar o ponteiro)
  2. está ligada no acompanhamento     → agente do FilunaAoVivo daquela impressora
  3. nenhuma das duas                   → "A impressora está desligada ou fora da rede" (nunca seleciona sozinho)
```

**Três línguas, num mapa só por agente** (o mesmo para os casos 1 e 2) [PROVADO que são três hoje:
`GUI/FilunaDispositivos.cpp:1989-2022`]:

| Família | Como o comando sai | Caso 1 (ativa) | Caso 2 (ao vivo) |
|---|---|---|---|
| Bambu LAN | métodos `command_*` | `MachineObject::command_*` | os mesmos métodos virtuais do agente (`Utils/IPrinterAgent.hpp:132-204`) |
| Klipper | `gcode_line` com G-code de `gcode_moonraker` (`GUI/FilunaDispositivos.cpp:130-161`) | `publish_json` | `FilunaAoVivo::comando(dev, "gcode:…")` (`GUI/FilunaAoVivo.cpp:499-500`) |
| Anycubic, CC2 (e outras `filuna_`) | `{"filuna": f}` | `publish_json` | `FilunaAoVivo::enviar` |

Regras do Despachante:

- **Eixos da Bambu:** `command_axis_control` inverte Y e Z quando a máquina não é CoreXY
  (`Utils/IPrinterAgent.hpp:187-189`). "É CoreXY" vem do **modelo** (`printer_type` → `printer_arch`:
  `GUI/DeviceCore/DevConfigUtil.cpp:126-139`, `GUI/DeviceManager.cpp:600-603`, `:2592-2597`), não do relatório. No caso
  2, usar `DevPrinterConfigUtil::get_printer_arch(printer_type)` do cadastro; **modelo desconhecido ⇒ mover Y/Z
  escondido**. Klipper continua com `gcode_moonraker`, que não inverte nada.
- **Troca da ativa:** chamar `FilunaAoVivo::ativa(dev_id)` dentro de `DeviceManager::set_selected_machine` e esperar o
  desligamento do agente ao vivo (prazo ~3 s, contando o repasse da câmera Bambu) antes de conectar.
- **Não soltar o agente ao vivo durante um envio** (Farm usa `FilunaAoVivo::imprimir`).
- **Linhas de execução:** `dispositivos.controle` hoje é síncrono na linha da tela (`GUI/FilunaPanel.cpp:1577-1580`);
  passa ao modelo assíncrono de `diagnosticar.rodar` (`GUI/FilunaPanel.cpp:920-930`). `FilunaPanel::broadcast`
  (`:870-874`) só na linha da tela (de outra linha, via `CallAfter`). `MachineObject*` é apagado em vários pontos
  (`GUI/DeviceCore/DevManager.cpp:137`, `:171`, `:642`, `:673`; `GUI/GUI_App.cpp:4509`): usar o padrão `na_janela`
  (`GUI/FilunaImpressao.cpp:1655`).
- **Dado velho:** o ao vivo considera "ligada" com relatório de até 5 min (`GUI/FilunaAoVivo.cpp:375`). Extrudar,
  mover, home e carregar só com relatório de até **15 s**, impressora **parada** e temperatura **da ferramenta certa**
  (a U1 tem várias). Aquecer e luz: relatório de até 5 min basta.
- **Confirmação:** mover, home, extrudar, carregar e aquecer pedem confirmação com o nome da impressora ("Mover o Z
  da Kobra X 10 mm?"), sempre fora da ativa e também na ativa (a tela promete isso em `web/dispositivo.html:519`).
- **Não abre canal genérico de G-code para a tela.** Só os tipos da tabela da seção 3.

---

## 3. Mapa de controles por família (pergunta 3)

✔ = existe e o código manda [PROVADO]; ✘ = não existe, a tela diz "Não existe nesta impressora"; ? = [SUPOSIÇÃO],
escondido até teste real. "MO" = `MachineObject` (`GUI/DeviceManager.cpp`).

### 3.1 Como é hoje (o problema) [PROVADO]

- Lista fixa por agente em `GUI/FilunaDispositivos.cpp:117-127`; quem não está nela cai em `CONTROLES_PADRAO`
  (`:164-171`), e com sistema de cores ganha também carregar/descarregar (`:551-554`).
- `filuna_flashforge_lan`, `filuna_prusalink`, `filuna_elegoo_sdcp` e `orca` não estão na lista ⇒ ganham os botões
  padrão; o agente devolve sucesso sem fazer nada (`Utils/FilunaFlashforgeAgent.cpp:386-389`,
  `Utils/FilunaPrusaLinkAgent.cpp:309-312`, `Utils/FilunaElegooSDCPAgent.cpp:407-410`, `Utils/OrcaPrinterAgent.cpp:47-50`);
  a tela diz "Comando enviado para a impressora." (`web/dispositivo.html:609`). A Flashforge informa a estação de
  material (`Utils/FilunaFlashforgeAgent.cpp:222-225`), então ganha também carregar/descarregar falsos.
- Extrudar/Recuar não existe na tela (tipos em `GUI/FilunaDispositivos.cpp:1952-1986`).

### 3.2 Tabela por controle

| Controle | Bambu LAN | Klipper (`snapmaker`, `qidi`, `crealityprint`, `moonraker`) | Anycubic LAN | Elegoo CC2 | CC1 (SDCP) | Flashforge | PrusaLink |
|---|---|---|---|---|---|---|---|
| Bico | ✔ MO `command_set_nozzle` (1691) / 2 bicos `command_set_nozzle_new` (1697) | ✔ `M104` (`gcode_moonraker`) | ✔ (`FilunaAnycubicLanAgent.cpp:1095-1107`) | ✔ 1028 (`FilunaElegooCC2Agent.cpp:565-566`) | ? | ? | ✘ |
| Mesa | ✔ `command_set_bed` (1685) | ✔ `M140` | ✔ | ✔ 1028 (`:567-568`) | ? | ? | ✘ |
| Câmara | ✔ `command_set_chamber` (1718) se `SupportChamberEdit()` (`DeviceCore/DevChamber.h:17`) | ? | ✘ | ? | ✘ | ✘ | ✘ |
| Eixos X/Y/Z | ✔ `command_axis_control` (2014) com inversão por modelo (seção 2.4) | ✔ `G91/G1/G90` (`gcode_moonraker`) | ✔ não imprimindo (`:1108-1126`) | ✔ 1027 (`:571-572`) | ? | ? | ✘ |
| Home | ✔ `command_go_home` (1562) | ✔ `G28` | ✔ (`:1110-1120`) | ✔ 1026 (`:569-570`) | ? | ? | ✘ |
| **Extrudar / Recuar** | ✔ `command_axis_control("E", 1, ±10, 900)` ou `command_extruder_control` com `is_enable_np` (= painel, `StatusPanel.cpp:4268-4297`) | ✔ novo tipo em `gcode_moonraker`: `M83` + `G1 E±10 F900` | ✘ (`:1206-1212`) | ? | ✘ | ✘ | ✘ |
| Carregar / descarregar | ✔ `command_ams_change_filament` (1736) | ? (macros por modelo) | ✔ (`:1127-1140`) | ✔ 2001/2002 (`:585-588`) | ✘ | ✘ | ✘ |
| Ventilador peça | ✔ `command_control_fan(1, v)` (`DeviceCore/DevFan.cpp:53-57`) | ✔ `M106 S` | ✔ | ✔ 1030 | ? | ? | ✘ |
| Ventilador aux / câmara | ✔ `command_control_fan(2|3, v)` | ? | ✔ | ✔ 1030 | ? | ? | ✘ |
| Luz | ✔ `GetLamp()->CtrlSetChamberLight` | ? | ✔ (`:1144-1146`) | ✔ 1029 | ? | ? | ✘ |
| Velocidade | ✔ `command_set_printing_speed` (1935) | ✔ `M220` | ✔ só imprimindo | ✔ 1031 | ? | ? | ✘ |
| Pausar / continuar / parar | ✔ (1579-1620) | ✔ (`MoonrakerPrinterAgent.cpp:2558-2574`) | ✔ (`:1222-1223`) | ✔ (`FilunaElegooCC2Agent.cpp:159-178`) | ✔ (`FilunaElegooSDCPAgent.cpp:406-410`) | ✔ (`FilunaFlashforgeAgent.cpp:232-241`) | ✔ (`FilunaPrusaLinkAgent.cpp:303-308`) |
| Pular peça | ✔ `command_task_partskip` se `is_support_partskip` | ✔ `EXCLUDE_OBJECT` (`GUI/FilunaImpressao.cpp:1671-1673`) | ? | ? | ✘ | ✘ | ✘ |
| AMS: RFID / calibrar / bandeja | ✘ hoje (padrão recusa: `IPrinterAgent.hpp:115-122`; agente LAN não sobrescreve: `FilunaBambuLanAgent.hpp:33-69`) | ? | ✔ secar ACE (`:1147-1160`) | ? | ✘ | ✘ | ✘ |
| Parada de emergência | ✘ (fora da tela hoje) | ✔ `M112` | ✘ | ✔ 1007 | ✘ | ✘ | ✘ |

Notas: Bambu só com Modo LAN e Modo desenvolvedor ligados pelo cliente (`GUI/FilunaDispositivos.cpp:1899-1900`).
Extrudar deixa o Klipper em extrusão relativa (`M83`) — os G-codes de início de impressão redefinem isso [SUPOSIÇÃO:
conferir no início de G-code da U1/K2/Qidi].

### 3.3 Onde mora a lista (decisão revista)

Um **arquivo só, sem tela e sem wx**: `Utils/FilunaControles.hpp`, com a tabela por agente, os controles "só imprimindo",
os que "não existem" e a tradução para G-code do Klipper. Usado pelo cartão, por `controle()` e (na E2) pelo
Despachante nos dois casos. O método virtual por agente proposto na revisão 1 fica para depois (E7): hoje ele espalharia
a lista em oito arquivos sem ganho; a tabela única já é testável e já diz a verdade.
Os sinais do motor (`has_ipcam`, `is_support_partskip`, `SupportChamberEdit()`, `GetLamp()`, `GetFan()`, `HasAms()`,
`is_enable_np`) entram na E7, junto com os controles novos.

---

## 4. Erros: o resultado real volta para a tela (pergunta 4)

### 4.1 Hoje [PROVADO]

- `controle()` responde `ok` sempre que o agente devolveu 0 (`GUI/FilunaDispositivos.cpp:2023-2025`); a tela escreve
  "Comando enviado para a impressora." (`web/dispositivo.html:604-609`, `:641`).
- Moonraker devolve sucesso antes do Klipper executar (`Utils/MoonrakerPrinterAgent.cpp:1330-1354`), também para comando
  desconhecido (`:1399`) e para temperatura de mesa/bico (`:1369-1391`, sem retorno nenhum). O resultado do `gcode_line`
  chega depois (`:1350-1353`) e só vai para o registro (`GUI/DeviceManager.cpp:4192-4194`); o motivo do Klipper é
  descartado (`Utils/MoonrakerPrinterAgent.cpp:1525-1546`). Pausar/continuar/cancelar não esperam (`:2558-2574`).
- CC2 tem pedido com espera (`Utils/FilunaElegooCC2Agent.cpp:210-235`), mas os controles usam o sem espera
  (`:594-597`).
- Bambu: o `MachineObject` já entende as recusas por `err_code` (`GUI/DeviceManager.cpp:3429-3437`) — hoje elas viram a
  janela `DeviceErrorDialog`.

### 4.2 Proposta (etapa E3)

1. Estados na tela: "Pedido enviado — esperando a impressora…" → "Feito" / "A impressora recusou: <motivo simples>" /
   "A impressora não respondeu em 15 s. Confira na tela dela." / "Não existe nesta impressora".
2. Guarda de resultados `Utils/FilunaResultados.hpp` (`set_resultado(dev_id, pedido, ok, motivo)`), escrita por
   qualquer linha; o aviso à tela vai por `CallAfter` → `FilunaPanel::broadcast("dispositivos.resultado", …)`.
3. Por família (primeira parte da E3: só Klipper e CC2, com Moonraker e CC2 falsos no laboratório):
   - Klipper: `send_gcode_async` passa o corpo da resposta; o agente grava o resultado; temperatura e pausar/continuar/
     cancelar também. Tradução das recusas comuns ("Must home axis first" → "Zere os eixos antes (botão Home)";
     "Extrude below minimum temp" → "Aqueça o bico antes"; "Move out of range" → "Esse movimento passa do limite")
     [SUPOSIÇÃO: textos exatos conferidos na U1/K2/Qidi].
   - CC2: controles por `request_wait`, numa linha separada.
   - Bambu (segunda parte): usar o `err_code` que o `MachineObject` já lê; no ao vivo, pegar a confirmação **antes** de
     `ao_receber` misturar o relatório (`GUI/FilunaAoVivo.cpp:113-125`), senão ela se perde.
   - Flashforge / PrusaLink: código HTTP.
4. Silêncio das janelas do Orca (tabela 1.5) **só junto** com o aviso visível no cartão: laser na retomada,
   "Failed to start print job", senha incorreta, falha de conexão. Nada some.

---

## 5. Câmera (pergunta 5)

### 5.1 O que o motor do Orca dá [PROVADO]

- `get_camera_stream_mode()` / `get_camera_url()` (`Utils/IPrinterAgent.hpp:62-69`, `:455`, `:478`), usados só pelo
  painel do Orca (`GUI/MediaPlayCtrl.cpp:232-255`, `GUI/StatusPanel.cpp:2424-2427`), uma câmera (a do agente ativo).
- **Nenhum agente em C++ preenche esses métodos** (só o tradutor Python,
  `plugin/pluginTypes/printerAgent/PrinterAgentPluginCapabilityTrampoline.hpp:185-190`).
- O que funciona é a guarda do Filuna por impressora (`Utils/FilunaCameraUrls.hpp:22-45`), preenchida por Anycubic
  (`FilunaAnycubicLanAgent.cpp:563`, `:720`), CC2 (`FilunaElegooCC2Agent.cpp:276`), Klipper
  (`MoonrakerPrinterAgent.cpp:2687-2708`), Detetive; Bambu pelo `MachineObject` e repasse
  (`GUI/FilunaDispositivos.cpp:569-590`); Creality WebRTC (`:453-470`).

**Decisão:** a câmera continua pela guarda do Filuna.

### 5.2 Tipo do vídeo adivinhado pelo endereço [PROVADO] — etapa E5

- O cartão só marca FLV se o endereço tiver `/flv` (`GUI/FilunaDispositivos.cpp:479-481`); a tela trata o resto como
  MJPEG (`web/dispositivo.html:493-495`). O repasse já devolve o `Content-Type` da impressora
  (`Utils/FilunaCameraRelay.hpp:291-330`).
- Correção: guarda com tipo verificado pelos primeiros bytes (`flv | mjpeg | jpeg | webrtc | rtsp_flv`; o agente
  Anycubic já tem `resposta_e_flv`/`camera_responde`, `FilunaAnycubicLanAgent.cpp:488-535`); a tela escolhe o tocador
  pelo tipo.
- A tela só mostra a câmera da **ativa** (`web/dispositivo.html:493-494`); a Bambu não ativa fica sem câmera no cartão
  (o repasse Bambu só é preparado no `card` da ativa: `GUI/FilunaDispositivos.cpp:569-590`). Isso entra na E2.

### 5.3 Kobra X — APROVADO pelo dono em 21/12 (entra depois da E1b)

- [INFORMADO] `info.urls.rtspUrl = http://IP:18088/live/<token>`.
- [PROVADO] O agente guarda `info` (`FilunaAnycubicLanAgent.cpp:877-879`) e lê `urls.fileUploadurl` (`:1340-1344`), mas
  não `rtspUrl`: a sonda tenta endereços fixos (`:546-553`) e a resposta do vídeo só aceita `url/flv_url/stream_url`
  (`:709-715`).
- Correção aprovada (seção 11): ler `rtspUrl` **exatamente como veio**, só se for `http://` no **mesmo IP** da
  impressora (regra de `:713`); testar os primeiros bytes; tipo `flv`; tentar antes dos endereços fixos.
- Token escondido em: registros (`FilunaAnycubicLanAgent.cpp:559`, `:706`), diagnóstico e Raio X
  (`GUI/FilunaDiagnostico.cpp:862-873`, envio `:200-215`), Autoverificação (`GUI/FilunaAutoverificacao.cpp:143-149`,
  `:179`, `:383-384`, envio `:283-292`), Detetive (hoje já manda só o tipo do serviço, `GUI/FilunaDetetive.cpp:142-150`
  — manter, com teste) e sincronização da conta (`conexao_json` com `camera_url`, `GUI/FilunaDispositivos.cpp:1608-1624`).
  Função única `Filuna::mascarar_url` (troca o que vem depois de `/live/` por `***`) para registros, e o filtro da E1b
  para tudo que sai do computador. O endereço com token só circula pelo repasse local `127.0.0.1`.

### 5.4 O que sai do computador hoje (achado) [PROVADO]

A frase da revisão 1 "o que vai ao site já é só verdadeiro/falso" estava **errada**. Ela só valia para
`sincronizar_estado`. Saem também:

- **Raio X** (`GUI/FilunaDiagnostico.cpp:862-873`, envio em `:200-215`): o cartão inteiro, com `ip`
  (`GUI/FilunaDispositivos.cpp:502`), `camera_url` e `camera_repasse` (`:472-478`; só o FLV da Creality WebRTC é tirado),
  e o relatório bruto da Anycubic (`FilunaAnycubicLanAgent.cpp:877-879`, `:922`), que inclui `info.urls` — com a Kobra X,
  incluiria o `rtspUrl` com token.
- **Autoverificação**: o endereço de câmera que respondeu vai no relatório e no `autoconfig`
  (`GUI/FilunaAutoverificacao.cpp:179`, `:383-384`).
- **Sincronização da conta**: a tabela `impressora_conexao` guarda `ip`, `codigo` e `conexao_json`
  (`src/slic3r/Filuna/FilunaDb.cpp:106`, `:506-520`; gravada em `GUI/FilunaDispositivos.cpp:1608-1624`, lida em `:1656`).
  [INFORMADO] a sincronização copia essa tabela para a conta. **Decidido pelo dono em 21/12 (seção 11):** isso continua,
  de propósito — o IP, o código de acesso e o `conexao_json` vão para a conta para que, se o cliente trocar de PC ou abrir
  o Filuna em outro computador, tudo conecte sozinho. A sincronização fica **fora** da limpeza da E1b. Exceção mantida:
  o token do vídeo da Kobra X não entra no `conexao_json`.

Etapa **E1b — limpar o que vai ao site**, antes da Kobra X (seção 7).

---

## 6. Envio (pergunta 6)

### 6.1 Hoje [PROVADO]

| Marca | Caminho do Imprimir |
|---|---|
| Bambu LAN (`filuna_bambu_lan`) | **Janela do Orca** (`SelectMachineDialog` → `PrintJob` → agente) — seção 1.3 |
| Outras `filuna_*` (Anycubic, CC2, CC1, Flashforge, PrusaLink) | Botão "Enviar" (`GUI/Plater.cpp:4766-4767`) → `FilunaImpressao::imprimir` (`:22974-22979`) → `start_local_print`/`start_send_gcode_to_sdcard` (`GUI/FilunaImpressao.cpp:794`); exige impressora conectada (`:559-569`) |
| Klipper | `PrintHost` Moonraker (`GUI/FilunaImpressao.cpp:466-480`, `GUI/Plater.cpp:22987-22994`), com a trava da U1 (`Utils/PrintHost.cpp:532-575`) |
| Farm (qualquer marca, inclusive U1) | `start_local_print` do agente ativo ou do ao vivo (`GUI/FilunaImpressao.cpp:1617-1628`) — **sem trava da U1** |
| `bbl` | Janela do Orca. Fora do plano. |

### 6.2 Trava da U1 única (etapa "Trava", antes da E2, sem depender de `motor_unico`)

- `Filuna::Safety::conferir_envio(modelo, caminho, conferir, use_3mf)` → `{decisao, texto}`, usada em `Utils/PrintHost.cpp`
  (troca o bloco `:536-575`), `GUI/FilunaImpressao.cpp:794`, `:1617-1628` e `GUI/FilunaAoVivo.cpp:464-479`.
- O modelo vem **do cadastro da impressora** (como já faz `GUI/FilunaImpressao.cpp:1228-1232`), não do perfil aberto.
- Conferir arquivo grande (até 50 MB) **fora da linha da tela**.
- Sai no beta **junto** com a regra corrigida; a regra antiga continua escolhível por chave própria
  (`filuna_u1_regra = antiga|nova`), além da opção de desligar que já existe (`filuna_u1_conferencia`).
- Testes: seção 7, E0.4.

### 6.3 Imprimir da Bambu pelo Filuna (E6)

Com `motor_unico`, desviar Imprimir/Imprimir todas/Ctrl+P (`GUI/Plater.cpp:15542-15544`, `:15692`,
`GUI/MainFrame.cpp:1147`) para `FilunaImpressao::imprimir` quando `agente_filuna()`. **Antes**, listar o que a
`SelectMachineDialog` faz hoje para a Bambu e decidir portar ou descartar, item a item:
detecção da marca da placa (`GUI/SelectMachine.cpp:724`, `:3825-3829`), timelapse interno (`:3784`), baixa automática
do estoque (`:3831-3836`), mapa do AMS (`m_ams_mapping_result`), nivelamento, calibração de fluxo, pulo para o painel
no fim (`:3592`). Nada sai do caminho atual sem a lista fechada.

### 6.4 Klipper continua no `PrintHost` (decisão revista)

Mandar Klipper pelo agente perderia [PROVADO pelos revisores, conferido por amostra]: enviar sem impressora
conectada (`GUI/FilunaImpressao.cpp:559-569`), pós-processamento (`GUI/BackgroundSlicingProcess.cpp:289-297`), nome/
pasta/"só enviar" da janela de envio, `.gcode.3mf`, segunda tentativa da Creality depois de 404
(`Utils/PrintHost.cpp:576-590`), barra com cancelar, eventos de envio, e o agente lê o perfil aberto
(`Utils/MoonrakerPrinterAgent.cpp:553-557`) e sobrescreve sem perguntar (`:2487-2540`). **Klipper fica no
`PrintHost`.** Só a Farm continua pelo agente (já é assim), agora com a trava (6.2).

---

## 7. Plano em etapas (ordem nova)

Regras de todas as etapas: documentar antes de compilar; laboratório antes de impressora; impressora física só com
alguém presente.

**Chave `motor_unico`** (`GUI/FilunaChaves.cpp:24-27`, lista `CONHECIDAS`; o servidor liga por conta/canal; teste
interno por `filuna_chaves_local`). Lida **uma vez** ao abrir o programa (e ao trocar de conta), guardada num
`std::atomic<bool>` e entregue aos agentes por um setter; ninguém relê no meio de um comando.

| Com `motor_unico` = 0 (estável) | Com `motor_unico` = 1 (beta) |
|---|---|
| Lista de controles e textos da 2.5.119 | Botões honestos (E1), resposta real (E3), tipo da câmera (E5), Despachante (E2), Extrudar (E4), Imprimir Bambu pelo Filuna (E6), janelas do Orca caladas |

**O que a chave NÃO desliga** (fica igual com 0 e com 1): a limpeza do que vai ao site (E1b), a trava única da U1
(seção 6.2, com chave própria), a máscara de token em registros, e correções dentro dos agentes que só passam a
informar mais (ex.: o Moonraker devolver o motivo; o agente Anycubic ler `rtspUrl`). O efeito visível dessas últimas só
aparece quando a tela (atrás da chave) as usa.

**Regra de uso da chave `motor_unico`** (programada na 2.5.120, seção 12):

- **Valores:** `0` = desligada = **versão estável** (tudo como a 2.5.119); `1` = ligada = **beta**. No servidor, a chave
  segue o mesmo esquema das outras (`slicer_chave.motor_unico`: `nenhum`, `admin`, `plano_beta`, `todos`, ver
  `FILUNA/DETETIVE.md` seção 2); ligar para `todos` só depois do teste real da E1 (Flashforge, PrusaLink e CC1 com alguém
  presente). [SUPOSIÇÃO: o site ainda precisa aceitar o nome `motor_unico` na resposta de `/api/slicer/v1/chaves`; o
  programa só conhece nomes da lista `CONHECIDAS`.]
- **Teste interno num computador, sem o servidor:** `filuna_chaves_local = {"motor_unico": true}` na configuração do
  programa, e abrir o programa de novo.
- **Quando o programa lê:** `FilunaChaves::motor_unico()` guarda o valor num `std::atomic<bool>`: lê na primeira consulta
  (ao abrir o cartão), de novo quando `FilunaChaves::atualizar()` começa (abrir o programa, trocar de conta, ou a tela
  pedir as chaves depois de 10 minutos) e quando a resposta do servidor chega. Nenhum comando relê a chave no meio.
- **O que muda com 1 (E1):** o cartão ganha `controles_nao_existem`; Flashforge, PrusaLink, Elegoo CC1 (SDCP) e o agente
  `orca` ficam sem botões de controle (só Pausar/Continuar/Cancelar) e com a linha "Não existe nesta impressora: …";
  Klipper mostra "Não existe nesta impressora: luz, ventilador auxiliar, ventilador da câmara, carregar filamento,
  descarregar filamento."; `dispositivos.controle` recusa o que não existe com
  `{"erro":"Este controle não existe nesta impressora.","nao_existe":true}`.
- **Voltar atrás:** chave em 0 (ou tirar a linha de `filuna_chaves_local`). Com 0 o cartão não leva o campo novo e o
  texto de recusa é o de antes ("Este controle ainda não existe para esta impressora.").

Laboratório comum: sintaxe com `/root/trabalho/sintaxe-118-camwebrtc.sh` copiado para `sintaxe-120-motor.sh` com
`W=/root/trabalho/wt-120-motor`; `ctest` no executável `slic3rutils_tests` (lista em `tests/slic3rutils/CMakeLists.txt`);
JS com `node resources/web/filuna/<arquivo>.test.js`, também no workflow `.github/workflows/filuna-autoajuda.yml:34-40`.

### E0 — Só testes, mais uma extração sem efeito (especificação para programar já)

Objetivo: fotografar o comportamento da 2.5.119 antes de mudar qualquer coisa. Nada muda para o cliente.

**E0.1 Extração sem efeito — `src/slic3r/Utils/FilunaControles.hpp` (novo, só cabeçalho, sem wx, sem GUI)**

- `namespace Slic3r::Filuna::Controles`.
- Mover **literalmente**, sem mudar uma vírgula, de `GUI/FilunaDispositivos.cpp`: `CONTROLES` (`:117-127`),
  `gcode_moonraker` (`:130-161`), `CONTROLES_PADRAO` (`:164-165`), `controles_do_agente` (`:167-171`),
  `SO_IMPRIMINDO` (`:178-180`).
- Função nova pura, cópia exata da regra do cartão (`GUI/FilunaDispositivos.cpp:546-566`):
  ```cpp
  struct Lista { std::vector<std::string> controles, controles_impressao; };
  Lista lista_do_cartao(const std::string& agente, bool tem_cores, bool imprimindo);
  ```
- `GUI/FilunaDispositivos.cpp` passa a incluir o cabeçalho e chamar essas funções (no `card`, `:546-566`, e em
  `controle`, `:1943-1946`, `:1980-1984`, `:2017-2018`). Nenhum outro arquivo muda.

**E0.2 `tests/slic3rutils/test_filuna_controles.cpp` (novo; entra na lista do `CMakeLists.txt`)** — tag `[FilunaControles]`

Saída esperada (igual à 2.5.119):

| Caso | `controles` | `controles_impressao` |
|---|---|---|
| `filuna_elegoo_cc2`, sem cores, parada | `bico, mesa, home, mover, luz, ventilador, ventilador_aux, ventilador_caixa, velocidade, carregar, descarregar, emergencia, arquivos` | vazio |
| `filuna_anycubic_lan`, parada | `bico, mesa, home, mover, luz, ventilador, ventilador_aux, ventilador_caixa, carregar, descarregar, secar, arquivos` | `velocidade` |
| `filuna_anycubic_lan`, imprimindo | a lista acima com `velocidade` na posição original (depois de `ventilador_caixa`) | vazio |
| `snapmaker`, `qidi`, `crealityprint`, `moonraker` | `bico, mesa, home, mover, ventilador, velocidade, emergencia` | vazio |
| `filuna_bambu_lan` e `bbl`, sem cores | `bico, mesa, home, mover, luz, ventilador, ventilador_aux, ventilador_caixa, velocidade` | vazio |
| `filuna_bambu_lan` e `bbl`, com cores | a mesma + `carregar, descarregar` | vazio |
| `filuna_flashforge_lan`, `filuna_prusalink`, `filuna_elegoo_sdcp`, `orca` (com e sem cores) | igual ao padrão (é a mentira de hoje; **este caso muda de propósito na E1**) | vazio |

`gcode_moonraker` (G-code de mover idêntico à 2.5.119):

| Entrada (`command`, …) | Saída exata |
|---|---|
| `mover`, `eixo z`, `distancia 10` | `"G91\nG1 Z10 F600\nG90"` |
| `mover`, `eixo x`, `distancia -1` | `"G91\nG1 X-1 F3000\nG90"` |
| `mover`, `eixo y`, `distancia 50` | `"G91\nG1 Y50 F3000\nG90"` |
| `home`, `eixos xyz` | `"G28"` |
| `home`, `eixos xy` | `"G28 X Y"` |
| `bico 210` / `mesa 60` | `"M104 S210"` / `"M140 S60"` |
| `ventilador 50` | `"M106 S127"` |
| `velocidade 0/1/2/3` | `"M220 S50"`, `"M220 S100"`, `"M220 S124"`, `"M220 S166"` |
| `emergencia` | `"M112"` |
| `luz` (não existe no Klipper) | `""` |

**E0.3 Eixos da Bambu — `tests/slic3rutils/test_filuna_controles.cpp`, tag `[FilunaEixos]`**

Um agente gravador mínimo (`class AgenteGravador : public IPrinterAgent`, implementa os 24 métodos puros com retorno
neutro e guarda o último `json_str` de `send_message_to_printer`). Chama o `command_axis_control` padrão
(`Utils/IPrinterAgent.hpp:182-204`) com `lan_mode = true` e os mesmos valores que `controle()` usa
(`GUI/FilunaDispositivos.cpp:1997-1999`: unidade 1.0, F3000 para X/Y, F900 para Z). Saída esperada no campo
`print.param`:

| Máquina | Pedido | `param` |
|---|---|---|
| CoreXY (X1, P1, H2D) | Z +10 | `"G91 \nG1 Z10.0 F900\nG90 \n"` |
| CoreXY | X -1 | `"G91 \nG1 X-1.0 F3000\nG90 \n"` |
| i3 (A1, A1 mini) | Z +10 | `"G91 \nG1 Z-10.0 F900\nG90 \n"` (invertido: é o que a 2.5.119 e o Bambu Studio fazem) |
| i3 | Y +10 | `"G91 \nG1 Y-10.0 F3000\nG90 \n"` |
| i3 | X +10 | `"G91 \nG1 X10.0 F3000\nG90 \n"` |
| qualquer | E +10, F900 | `"M83 \nG0 E10.0 F900\n"` |
| qualquer | eixo "Q" | retorno `-1`, nada enviado |

E a origem da inversão: `DevPrinterConfigUtil::get_printer_arch` lendo `resources/printers/` dá `ARCH_I3` para a A1 e a
A1 mini e `ARCH_CORE_XY` para X1/P1 [SUPOSIÇÃO sobre os códigos (`N1`, `N2S`, `BL-P001`…, tabela
`modelo_pela_serie` em `Utils/FilunaBambuLanAgent.cpp`); o teste confirma ou corrige].

**E0.4 Trava da U1 — acrescentar em `tests/slic3rutils/test_filuna_gcode_safety.cpp`** (tag `[FilunaGCodeSafety]`)

Usando o `base()` que já existe no arquivo (5 camadas de um quadrado de 20 mm em X100..120 Y100..120, topo em Z1.0):

| Caso | G-code acrescentado | Esperado |
|---|---|---|
| S1 colisão de deslocamento | `G1 X110 Y90 Z0.5 F6000` / `G1 X110 Y130` | `Block`, `collisions.front().line` = linha do segundo `G1` |
| S2 troca de ferramenta | `T1` / `G1 X110 Y90 Z0.5` / `G1 X110 Y130` | `Block` |
| S3 purga final baixa | `; stop printing object` / `G1 X110 Y90 Z0.5` / `G1 X110 Y130 F12000` | `Block` (cauda final crítica, `FilunaGCodeSafety.hpp:327`) |
| S4 sem colisão | `G1 Z2` / `G1 X110 Y130` | `Pass` |
| S5 arquivo grande | 50 MB + 1 byte | `decision != Pass` e `explanation == "GCODE_EMPTY_OR_TOO_LARGE"` (`FilunaGCodeSafety.hpp:92-95`) |

Se S1–S3 não derem `Block`, **isso é um achado** (a trava não pega a colisão) e vai para o documento antes da etapa
"Trava".

Testes com os G-codes oficiais (só rodam com a variável `FILUNA_CASOS_U1` apontando para
`/srv/filuna-homolog/res/paridade-snapmaker/casos`; sem ela, `SKIP`):

- **M1 mutante** (tag `[FilunaGCodeSafety][U1Oficial]`): para 073, 075 e 076 `cubo-oficial-A/plate_1.gcode`, achar a
  10ª linha `;LAYER_CHANGE`, pegar o X/Y do último `G1` com `E` positivo antes dela, e inserir depois dela
  `G1 X<x> Y<y> Z0.3 F6000` + `G1 X<x+5> Y<y>`. Esperado: `Block`, e a colisão aponta a linha inserida (±1).
- **R1 relatório** (tag escondida `[.][U1Relatorio]`, roda só à mão): para os 18 arquivos
  (`{073,075,076}/{cubo,cores}-{oficial-A,oficial-B,compilado}/plate_1.gcode`), imprimir decisão, explicação,
  contagens e, para cada colisão e aviso, linha, camada, X/Y/Z, topo impresso, motivo, **o texto da linha e 3 linhas
  antes e depois**. Sem exigir `Pass`: a saída serve para achar, linha a linha, o motivo do falso positivo [INFORMADO].

**E0.5 JS — `web/dispositivo-controles.js` + `web/dispositivo-controles.test.js` (novos)**

- Extrair de `web/dispositivo.html` só funções puras (nenhuma mudança de comportamento): `tem(v, ativa, k)` (hoje
  `:451`), `tocadorDaCamera(v, ativa, temMpegts)` → `{flv, camVivo}` (hoje `:493-494`) e `textoDepoisDoControle(r)` →
  texto (hoje `:605-609`). O HTML passa a carregá-las (`<script src="dispositivo-controles.js">`) e chamá-las.
- Teste em node (padrão de `web/moeda.test.js`), saídas iguais à 2.5.119: `tem` falso quando não ativa;
  `tocadorDaCamera({camera_url:"http://10.0.0.5:18088/flv", camera_flv:"http://127.0.0.1:1/cam?u=x"}, true, true)` →
  `flv` preenchido; `camera_url` com `/live/abc` e sem `camera_flv` → `camVivo` = repasse (a falha de hoje, fotografada);
  `textoDepoisDoControle({ok:true})` → `"Comando enviado para a impressora."`.
- Acrescentar `node resources/web/filuna/dispositivo-controles.test.js` ao workflow
  (`.github/workflows/filuna-autoajuda.yml`, junto das linhas `:36-40`, e ao filtro `paths`).

**E0 — vai ao cliente sem impressora física?** Sim: a extração (E0.1, E0.5) pode ir na próxima versão, porque os testes
provam que nada mudou. **Teste na impressora real:** nenhum.

### E1 — Botões honestos (especificação para programar já)

Objetivo: a tela só mostra o que a marca faz; o resto aparece numa linha "Não existe nesta impressora: …".

**Arquivos e funções**

1. `GUI/FilunaChaves.cpp:24-27`: acrescentar `"motor_unico"` em `CONHECIDAS`, e a linha de comentário no cabeçalho de
   `GUI/FilunaChaves.hpp`. Ler uma vez (`std::atomic<bool>`), atualizado quando `FilunaChaves::atualizar` termina.
2. `Utils/FilunaControles.hpp`:
   - `const std::map<std::string, std::vector<std::string>> CONTROLES_HONESTOS` = `CONTROLES` + quatro entradas novas
     **vazias**: `filuna_flashforge_lan`, `filuna_prusalink`, `filuna_elegoo_sdcp`, `orca`.
   - `const std::vector<std::string> TODOS = {"bico","mesa","home","mover","luz","ventilador","ventilador_aux",
     "ventilador_caixa","velocidade","carregar","descarregar"}` (o que a tela sabe desenhar).
   - `Lista` ganha `nao_existem`; `lista_do_cartao(agente, tem_cores, imprimindo, bool honesto)`:
     `honesto == false` devolve exatamente a E0 (com `nao_existem` vazio); `honesto == true` usa `CONTROLES_HONESTOS`
     e, **para agentes com entrada explícita**, `nao_existem` = itens de `TODOS` fora de `controles` e de
     `controles_impressao`, na ordem de `TODOS`. Bambu/`bbl` continuam no padrão, com `nao_existem` vazio.
3. `GUI/FilunaDispositivos.cpp`:
   - `card()` (`:546-567`): chama `lista_do_cartao(..., motor_unico)`; grava `c["controles_nao_existem"]`.
   - `controle()` (`:1943-1946`): com `motor_unico`, usa `CONTROLES_HONESTOS`; tipo fora da lista responde
     `{"erro":"Este controle não existe nesta impressora.","nao_existe":true}`. Com a chave em 0 continua o texto de
     hoje ("Este controle ainda não existe para esta impressora.").
4. `web/dispositivo-controles.js`: `NOMES = {bico:"aquecer o bico", mesa:"aquecer a mesa", home:"zerar os eixos",
   mover:"mover os eixos", luz:"luz", ventilador:"ventilador da peça", ventilador_aux:"ventilador auxiliar",
   ventilador_caixa:"ventilador da câmara", velocidade:"velocidade", carregar:"carregar filamento",
   descarregar:"descarregar filamento"}` e `linhaNaoExiste(v)` → `"Não existe nesta impressora: aquecer o bico, aquecer a
   mesa."` ou `""`.
5. `web/dispositivo.html`: o painel de controles (`:463`) passa a aparecer com `controles` **ou** `controles_nao_existem`
   não vazios; acrescentar a linha de `linhaNaoExiste(v)` no fim (no estilo da linha `:487`). O bloco "Controle local"
   (pausar/continuar/parar, `:519`) não muda.

**Testes e saída esperada**

- `test_filuna_controles.cpp`, novos casos com `honesto = true`:
  - `filuna_flashforge_lan` (com e sem cores), `filuna_prusalink`, `filuna_elegoo_sdcp`, `orca`: `controles` vazio,
    `controles_impressao` vazio, `nao_existem` = `TODOS` (11 itens, na ordem de `TODOS`).
  - `filuna_elegoo_cc2`: `controles` igual à E0; `nao_existem` vazio.
  - `filuna_anycubic_lan` parada: `controles` e `controles_impressao` iguais à E0; `nao_existem` vazio.
  - `snapmaker`/`qidi`/`crealityprint`/`moonraker`: `controles` igual à E0; `nao_existem` = `luz, ventilador_aux,
    ventilador_caixa, carregar, descarregar`.
  - `filuna_bambu_lan`, `bbl`: igual à E0; `nao_existem` vazio.
  - Todos os casos com `honesto = false`: idênticos à tabela da E0 (a fotografia continua passando).
- `dispositivo-controles.test.js`: `linhaNaoExiste({controles_nao_existem:["bico","mesa"]})` →
  `"Não existe nesta impressora: aquecer o bico, aquecer a mesa."`; lista vazia ou ausente → `""`.
- Laboratório de tela (sem impressora): abrir `dispositivo.html` com um estado falso de Flashforge — aparecem a linha
  "Não existe…" e os botões Pausar/Continuar/Parar; bico/mesa/eixos não aparecem.

**E1 — vai ao cliente sem impressora física?** Pode ir ao beta (chave ligada só no beta): só tira botões que
comprovadamente não fazem nada, e nenhum comando novo sai. **Teste real antes do estável:** abrir o cartão de uma
Flashforge, de uma PrusaLink e de uma CC1 e conferir que Pausar/Continuar/Parar seguem funcionando durante uma
impressão (alguém presente).
**Não pode quebrar:** botões de Anycubic (inclusive `secar`), CC2 (`arquivos`, `emergencia`), Klipper (`emergencia`),
Bambu/`bbl`. **Voltar atrás:** chave em 0.

### E1b — Limpar o que vai ao site (antes da Kobra X)

- Função pura `Filuna::para_o_site(json)` (novo `Utils/FilunaParaOSite.hpp`): tira `ip`, `codigo`, `camera_url`,
  `camera_repasse`, `camera_flv`, qualquer valor com `/live/` ou `token=`, e `info.urls` dos relatórios brutos; mantém
  "tem câmera" (verdadeiro/falso) e o tipo.
- Usar no Raio X (`GUI/FilunaDiagnostico.cpp:862-873`), na Autoverificação (`GUI/FilunaAutoverificacao.cpp:283-292`), no
  diagnóstico, no Detetive e nos registros. **A sincronização da conta fica fora** (decisão do dono, seção 11): o
  `conexao_json` (`GUI/FilunaDispositivos.cpp:1608-1624`) continua com IP e código; só o token do vídeo da Kobra X
  (`/live/<token>`) não entra nele.
- Teste: "nenhum JSON do Raio X, da Autoverificação, do diagnóstico ou do Detetive contém `/live/`, `ip` ou `codigo`"
  sobre cartões falsos de cada marca e o bruto da Anycubic com `info.urls.rtspUrl`; o resumo do Detetive
  (`GUI/FilunaDetetive.cpp:142-150`) sem endereço de vídeo; e o `conexao_json` da sincronização **com** IP e código, mas
  sem `/live/` (decisão do dono, seção 11).
- Fora da chave `motor_unico`. **Sem impressora física:** pode ir ao beta. **Teste real:** nenhum; conferir na
  homologação que o Raio X continua mostrando o diagnóstico.

### E3 (parte 1) — Resposta real para Klipper e CC2

- `Utils/MoonrakerPrinterAgent.cpp` (motivo do Klipper; temperatura e pausar/continuar/cancelar com resultado),
  `Utils/FilunaElegooCC2Agent.cpp` (`request_wait` fora da linha da tela), `Utils/FilunaResultados.hpp`,
  `GUI/FilunaPanel.cpp` (`dispositivos.controle` assíncrono), `web/dispositivo.html:604-609`, `:641`.
- Silêncio das janelas do Orca **só** com o aviso visível no cartão (laser, "Failed to start print job").
- Teste: Moonraker falso devolvendo 400 `{"error":{"message":"Must home axis first"}}` → "Zere os eixos antes";
  CC2 falso sem resposta → "não respondeu". **Sem impressora:** beta. **Teste real:** textos exatos das recusas na U1,
  K2 e Qidi; CC2 responde ao `request_wait`.

### E5 — Tipo da câmera; depois Kobra X

- `Utils/FilunaCameraUrls.hpp` (tipo), agentes passam o tipo, `GUI/FilunaDispositivos.cpp:447-482`,
  `web/dispositivo-controles.js` (`tocadorDaCamera` pelo tipo). Kobra X (5.3, aprovada) só depois da E1b.
- Não pode quebrar: Creality WebRTC (`GUI/FilunaDispositivos.cpp:453-470`), Bambu JPEG/RTSPS (`:569-590`), Detetive,
  câmera no site (`GUI/FilunaDispositivos.cpp:2045-2265`). **Teste real:** Kobra X (o `rtspUrl` toca? o token muda?
  expira?).

### Etapa "Trava" — trava da U1 única + regra corrigida (seção 6.2)

- Primeiro o relatório R1 da E0 explica cada alarme; a regra só muda com o motivo escrito. Fica fora de `motor_unico`;
  chave própria `filuna_u1_regra`. **Teste real:** envio de uma peça simples à U1 pela Farm e pelo Imprimir, com alguém
  presente.

### E2 — Despachante (seção 2.4, com confirmação, dado recente e troca sem conexão dupla)

- `GUI/FilunaDespacho.{hpp,cpp}`, `GUI/FilunaAoVivo.{hpp,cpp}`, `GUI/DeviceCore/DevManager.cpp` (`ativa` e espera dentro
  de `set_selected_machine`), `GUI/FilunaDispositivos.cpp`, `web/dispositivo.html:451`, `:493-494`; estado
  "conectando…" no cartão.
- Teste: agentes falsos; ativa pelo `MachineObject`, ao vivo pelo agente, desligada com mensagem; nenhuma troca de
  perfil; relatório com mais de 15 s bloqueia mover/home/carregar. **Teste real:** Bambu + Anycubic + U1 ligadas ao
  mesmo tempo; comandar cada uma sem abrir o cartão; contar as conexões MQTT da Bambu na troca.

### E4 — Extrudar / Recuar (primeiro só na ativa)

- Bambu pelos métodos do painel; Klipper por `gcode_moonraker` (`M83` + `G1 E±10 F900`); demais "não existe".
- Bico atual ≥ 170 °C da ferramenta ativa (`GUI/StatusPanel.cpp:128`); nunca aquece; um clique por vez esperando o
  resultado; no máximo 6 por minuto; bloqueado durante impressão (regra nova: testar); confirmação com o nome.
- **Teste real:** A1 e U1 com bico quente e frio, alguém presente.

### E6 — Imprimir da Bambu pelo Filuna (seção 6.3). Klipper fica no `PrintHost` (6.4).

### E7 — Controles que dependem de captura física

Flashforge, CC1/SDCP, CC2 (extrusão), Klipper (luz, câmara, carregar), AMS Bambu, sinais do motor (3.3), método de
capacidades por agente.

---

## 8. Regras do dono que valem em todas as etapas

1. **Nada de movimento ou aquecimento automático.** Hoje [PROVADO]: a preparação da tela só liga luz
   (`web/dispositivo.html:902-917`); a pausa da câmera IA só com a opção do cliente (`web/camera-ia.js:209`); a
   Autoverificação aquece bico 120 °C e mesa 50 °C e desliga, **por um clique do cliente**, que inicia o teste
   (`GUI/FilunaAutoverificacao.cpp:400-415`); o **ajuste assistido do site** manda G-code (ex.: `M104`) para a ativa ou
   pelo ao vivo quando o cliente aceita o ajuste (`GUI/FilunaImpressao.cpp:2745-2777`, `GUI/FilunaAoVivo.cpp:499-500`).
   Nada disso muda neste plano; o Despachante não abre canal genérico de G-code para a tela.
2. **Nada que contorne trava de fabricante:** `videoToken` da Creality fora; Bambu só com Modo LAN + Modo
   desenvolvedor ligados pelo cliente; plug-in fechado `bbl` fora. (Ler o `rtspUrl` que a Kobra X entrega no Modo LAN
   não é contorno — decisão do dono, seção 11.)
3. **Impressora física só com alguém presente.**
4. **Português simples na tela;** código de erro só no registro (`separar_codigo`, `GUI/FilunaDispositivos.cpp:75`).
5. **Uma conexão só por impressora** (seção 2.3).
6. **Confirmação** antes de mover, home, extrudar, carregar e aquecer (seção 2.4).

---

## 9. Dúvidas que só um teste na impressora real resolve

1. Bambu: `gcode_line` de extrusão aceito em LAN + modo desenvolvedor no firmware atual? A resposta traz
   `sequence_id`/`result`?
2. Bambu A1: o "Z +" da tela (que sai como `G1 Z-10.0`, igual ao Bambu Studio) sobe ou desce o bico na impressora?
3. Bambu: quantas conexões MQTT na rede local ao mesmo tempo (ativo + ao vivo + câmera + Bambu Handy)?
4. Klipper (U1, K1/K2, Qidi): textos das recusas; ventilador extra, luz, câmara; macros de carregar; o início de
   G-code volta para `M82`/`M83` depois de um Extrudar?
5. Kobra X: `rtspUrl` é FLV H.264? O token muda a cada abertura? Expira? Passa pelo repasse?
6. CC2: há método de extrusão? Erros chegam pelo `request_wait`?
7. Flashforge (AD5M/AD5X): quais comandos da API 8898 existem?
8. CC1 (SDCP): o comando 403 aceita temperatura/ventilador/luz parada?
9. U1: depois da regra corrigida, a trava segue pegando o perigo real e libera as peças comuns?
10. "Abra o cartão": os registros dos 9 casos mostram a seleção caindo por conexão perdida/falha?

---

## 10. Revisão de 21/12: o que mudou

Cada ponto foi conferido no código antes de aceitar.

**Aceitos (com a prova conferida)**

- A1 — Bambu imprime pela janela do Orca: `PresetBundle.cpp:1064-1069`, `Plater.cpp:4727-4735`, `:15542-15544`,
  `:15692`, `MainFrame.cpp:1147`, `:2754`, `:2778-2790`; itens da janela em `SelectMachine.cpp:724`, `:3784`,
  `:3825-3836`. Seções 1.3, 6.1, 6.3.
- A2 — pulos para a aba do Orca com a opção desligada (`MainFrame.cpp:5085-5094` cria o painel; chamadores
  conferidos, mais `SelectMachinePop.cpp:615` e `:785`). Tabela 1.5.
- A3 — "valor seguro" não existe: a inversão vem do modelo (`DevConfigUtil.cpp:126-139`, `DeviceManager.cpp:600-603`,
  `:2592-2597`). Klipper fica em `gcode_moonraker`. Seções 2.4, 3.2, E0.3.
- A4 — três línguas, mapa único. Seção 2.4.
- A5 — `desligar` não espera (`FilunaAoVivo.cpp:98-107`); `ativa` só pela tela (3 chamadas). Seções 2.3 e 2.4.
- M1 — controle síncrono (`FilunaPanel.cpp:1577-1580`), `broadcast` só na linha da tela, ponteiros apagados. Seção 2.4.
- M2 — Klipper fica no `PrintHost`. Seção 6.4.
- M3 — o que a chave desliga e o que não. Seção 7. Ajuste: a chave é do `FilunaChaves` (servidor por conta/canal), não
  um valor solto do app_config — é o mecanismo das funções novas desde a 2.5.107 e já atende R-M7.
- M4 — câmera só da ativa (`dispositivo.html:493-494`). Seção 5.2.
- M5 — a Autoverificação leva o endereço da câmera (`FilunaAutoverificacao.cpp:143-149`, `:179`, `:383-384`, envio
  `:283-292`); o Detetive só leva o tipo (`FilunaDetetive.cpp:142-150`). Seções 5.3 e E1b.
- M6 — `err_code` da Bambu (`DeviceManager.cpp:3429-3437`); confirmação antes da mistura (`FilunaAoVivo.cpp:113-125`).
- R-A1 — frase errada corrigida; Raio X, Autoverificação e `impressora_conexao` (`FilunaDb.cpp:106`, `:506-520`).
  Etapa E1b. Decisão do dono sobre o código de acesso na conta, pendente.
- R-A3 — `test_filuna_gcode_safety.cpp` só tem arcos (5 casos); o caso 38911 só existe como link externo
  (`qa/SNAPMAKER-U1-GCODE-IMUTAVEL-VALIDADOR-GEOMETRICO-20261107.md:30-36`); exigir `Pass` dos oficiais contradiz
  `PLANO-MESTRE-ENGENHARIA-E-CRONOGRAMA.md:359`. Trocado por S1–S5, mutante M1 e relatório R1.
- R-A4 — Farm sem trava (`FilunaImpressao.cpp:1617-1628`; `MoonrakerPrinterAgent.cpp:494-545` sem trava). Trava única
  antes da E2, fora da chave, com o modelo do cadastro (`FilunaImpressao.cpp:1228-1232`).
- R-M1 (confirmação), R-M2 (dado velho: `FilunaAoVivo.cpp:375`), R-M3 (limites da extrusão), R-M4 (regra antiga por
  chave), R-M6 (avisos visíveis), R-M7 (estável 0, beta 1).
- Baixa: linhas corrigidas (`DevManager.cpp:745-758`, `PrintHost.cpp:532-575`, `dispositivo.html:493-494`); B2
  (Mainsail escondido, `Plater.cpp:4769-4772`); B3 (estado "conectando…" no cartão, E2); B4 (a Autoverificação aquece
  por clique, §8.1); B5 (temperatura do Moonraker sem retorno, §4.1); "Failed to start print job" é aviso de barra.
  R-B1 (a fotografia exige igualdade para Anycubic `secar`, CC2 `arquivos`/`emergencia`, Klipper `emergencia`, `bbl` e
  `filuna_bambu_lan`: E0.2); R-B2 (`rtspUrl` como veio, mesmo IP); R-B3 (ajuste assistido em §8.1).

**Ajustados ou recusados (com o porquê)**

- **"Z+10 gera G1 Z10 por família"** (A3): aceito para Klipper e Bambu CoreXY; **recusado para Bambu i3 (A1/A1 mini)**.
  Prova: `Utils/IPrinterAgent.hpp:187-189` inverte Y/Z quando a máquina não é CoreXY, e a 2.5.119 manda pelo mesmo
  método (`GUI/FilunaDispositivos.cpp:1997-1999`); o teste exige "igual à 2.5.119", que para a A1 é `G1 Z-10.0`. Se
  isso está certo na máquina é a dúvida 2 da seção 9 (teste real); não é o teste de laboratório que deve mudar.
- **Método de capacidades por agente** (revisão 1, §3.3): adiado para a E7. A revisão A4 pede o mapa num lugar só, e a
  tabela única em `Utils/FilunaControles.hpp` faz isso hoje com menos risco.
- **"Nada sensível vai ao site" na E0:** não dá para testar antes de existir o filtro (os envios estão em código de
  tela com rede). O teste nasce na E1b, junto com `para_o_site`; a E0 só fotografa controles, eixos, trava e tela.
- **Ordem nova:** aceita. Única precisão: a etapa "Trava" vem antes da E2, mas **depois** do relatório R1 da E0 — a
  regra só muda com o motivo de cada alarme escrito.

---

## 11. Decisões do dono registradas

| Data | Decisão | Efeito no plano |
|---|---|---|
| 21/12/2026 | Sem painel nativo do Orca: o motor roda em segundo plano e o Filuna coleta controles, câmera, tudo | Todo o documento |
| 21/12/2026 | **Aprovado** ler o endereço de vídeo que a Kobra X informa no Modo LAN (`info.urls.rtspUrl`), usando exatamente como veio, só `http://` no mesmo IP da impressora, com o token escondido de registros, diagnóstico, Raio X, Autoverificação, Detetive e sincronização | Seção 5.3; pendência retirada; a câmera da Kobra X entra na E5, **depois** da E1b ("limpar o que vai ao site") |
| 21/12/2026 | A sincronização da conta **continua** levando o IP, o código de acesso e o `conexao_json` da impressora (`impressora_conexao`) para a conta do cliente, de propósito: se ele trocar de PC ou abrir o Filuna em outro computador, tudo conecta sozinho. A limpeza vale para Raio X, Autoverificação, diagnóstico, Detetive e registros. Exceção mantida: o token do vídeo da Kobra X não entra no `conexao_json` | Seções 0, 5.4 e E1b; pendência retirada |

---

## 12. Execução das etapas E0 e E1 (21/12/2026, laboratório)

### 12.1 O que foi feito

**E0 (sem mudar comportamento)**

- `src/slic3r/Utils/FilunaControles.hpp` (novo, só cabeçalho, sem wx, `namespace Slic3r::Filuna::Controles`): `CONTROLES`,
  `gcode_moonraker`, `CONTROLES_PADRAO`, `controles_do_agente` e `SO_IMPRIMINDO` copiados de
  `GUI/FilunaDispositivos.cpp`, e `Lista` + `lista_do_cartao(agente, tem_cores, imprimindo, honesto = false)` com a regra
  que o `card()` usava. `GUI/FilunaDispositivos.cpp` inclui o cabeçalho (declarações `using`), o `card()` chama
  `lista_do_cartao` e o `controle()` usa as mesmas tabelas.
- `tests/slic3rutils/test_filuna_controles.cpp` (novo, na lista do `CMakeLists.txt`): `[FilunaControles]` (tabelas da E0.2
  e G-code do Klipper) e `[FilunaEixos]` (agente gravador + `command_axis_control` padrão + `get_printer_arch`).
- `tests/slic3rutils/test_filuna_gcode_safety.cpp`: S1–S5, M1 (`[U1Oficial]`) e R1 (`[.][U1Relatorio]`).
- `web/dispositivo-controles.js` + `web/dispositivo-controles.test.js` (novos): `tem`, `tocadorDaCamera`,
  `textoDepoisDoControle`; `web/dispositivo.html` carrega o arquivo e chama as funções. Teste no workflow
  `.github/workflows/filuna-autoajuda.yml` (passo novo; os dois arquivos também listados em `paths`, que já cobria
  `resources/web/filuna/**`).

**E1 (atrás da chave `motor_unico`)**

- `GUI/FilunaChaves.cpp/.hpp`: `motor_unico` em `CONHECIDAS`, comentário no cabeçalho e `FilunaChaves::motor_unico()`
  (valor num `std::atomic<bool>`, regra na seção 7).
- `Utils/FilunaControles.hpp`: `CONTROLES_HONESTOS` (= `CONTROLES` + `filuna_flashforge_lan`, `filuna_prusalink`,
  `filuna_elegoo_sdcp`, `orca` vazias), `TODOS` (11 itens) e `Lista::nao_existem`.
- `GUI/FilunaDispositivos.cpp`: `card()` grava `controles_nao_existem` (só com a chave ligada); `controle()` com a chave
  usa `CONTROLES_HONESTOS` e recusa com `{"erro":"Este controle não existe nesta impressora.","nao_existe":true}`.
- `web/dispositivo-controles.js`: `NOMES` e `linhaNaoExiste(v)`; `web/dispositivo.html` mostra o painel também quando só
  há a linha "Não existe nesta impressora: …" (estilo da linha "Velocidade: este modelo só aceita…"). O bloco "Controle
  local" (Pausar/Continuar/Cancelar) não mudou.
- Traduções en/es: frases "Este controle não existe nesta impressora.", "Não existe nesta impressora:" e os nomes em
  minúsculas; padrões "Não existe nesta impressora: {0}.", "{0}, aquecer a mesa{1}" e "aquecer a mesa{0}"; trechos "luz"
  e "velocidade". `scripts/filuna-i18n/ignorar.json` ganhou as chaves de JSON `controles_nao_existem` e `nao_existe`.

### 12.2 Desvios da especificação (o código mandou)

1. As funções movidas ganharam `inline` (cabeçalho incluído em mais de um arquivo); o resto é cópia sem mudança.
2. `lista_do_cartao` tem `honesto` com valor padrão `false`: a chamada de 3 argumentos da E0 continua valendo.
3. `card()`: com a chave **desligada** o campo `controles_nao_existem` **não é gravado** (a especificação mandava gravar
   sempre); assim o cartão sai byte a byte igual ao da 2.5.119. Com a chave ligada o campo vai sempre (lista vazia
   quando nada falta). `cores_de(o)` passou a ser lido sempre (antes só para agente sem tabela); é só leitura.
4. `controle()`: com a chave ligada só a recusa da lista (`:1943-1946` da 2.5.119) muda de texto; as outras duas
   recusas internas ("ainda não existe", ramo padrão e G-code vazio do Klipper) ficaram como estavam — não são
   alcançadas por tipos da lista.
5. `motor_unico()` é lido na primeira consulta (abrir o cartão), não exatamente "ao abrir o programa"; também é relido
   no começo de `atualizar()` (troca de conta) e quando a resposta do servidor chega.
6. E0.3: a especificação citava "CoreXY (X1, P1, H2D)" e "i3 (A1, A1 mini)". `resources/printers` confirma e acrescenta:
   **N9 = Bambu Lab A2L também é i3** (inverte Y/Z); N7 = P2S é CoreXY; modelo desconhecido (série fora de
   `modelo_pela_serie`, arquivo ausente) vale CoreXY (sem inverter).
7. E0.3 no laboratório: o teste chama `DevPrinterConfigUtil::get_printer_arch` de verdade; para ligar sem o
   `libslic3r_gui` inteiro, o roteiro do laboratório compila só `DevConfigUtil.cpp` e liga com
   `--unresolved-symbols=ignore-all` (as funções de wx/`MachineObject` desse arquivo não são chamadas). No CI o teste
   entra no `slic3rutils_tests`, que já liga o `libslic3r_gui`.
8. M1: "último `G1` com `E` positivo" foi lido como o último `G1` com `E > 0` **e** com X e Y (senão não há X/Y para
   copiar).
9. S4 ganhou um segundo caso dentro de trecho crítico (depois de `T1`), porque o S4 original passa sem ser conferido
   (`checked_travels == 0`) e não prova nada sobre a folga.
10. Traduções: o padrão "Não existe nesta impressora: {0}." sozinho não basta — o padrão antigo "{0} mesa{1}" (de "3
    mesas") pegava "aquecer o bico, aquecer a mesa" e saía "aquecer a plate". Por isso os dois padrões com "aquecer a
    mesa"; conferido nas 2.047 combinações da linha em en e es (nenhuma palavra em português sobrando).
11. Laboratório de tela: os botões do "Controle local" são Pausar (ou Continuar, se pausada) e **Cancelar impressão**
    (não existe botão "Parar" separado).

### 12.3 Achados (a regra da trava NÃO foi mudada)

- **S1 não bloqueia.** Um deslocamento baixo (Z0.5) que atravessa a peça já impressa (topo Z1.0) **passa**: a regra só
  confere deslocamentos em "trecho crítico" — depois de `; stop printing object`/`EXCLUDE_OBJECT_END` em comentário, até
  25 linhas depois de um marcador de purga final, ou até 20 linhas depois de uma troca de ferramenta
  (`FilunaGCodeSafety.hpp`, variável `critical`). Fora disso, `checked_travels` fica 0. S2 (troca de ferramenta) e S3
  (cauda final) bloqueiam na linha 36, como o plano esperava. O teste fotografa o S1 como está ("ACHADO") até a etapa
  "Trava".
- **M1 não bloqueia** nos três casos: o deslocamento inserido depois da 10ª `;LAYER_CHANGE` de 073, 075 e 076
  `cubo-oficial-A` não é conferido (mesmo motivo do S1). 073 e 075 dão `Pass`; 076 dá `Block`, mas pela colisão que o
  arquivo já tinha (abaixo), não pela inserida.
- **R1 (18 arquivos):** `cubo` 073 e 075 = `Pass` (0 deslocamentos conferidos); `cubo` 076 = `Block` com 1 colisão na
  linha 3826 (camada 49, Z20, topo 20): é o movimento de limpeza (`;WIPE_START` … `G1 X126.837 Y127.417`, sem `E`) logo
  antes de `EXCLUDE_OBJECT_END` — a exceção da limpeza só vale quando a própria linha recua filamento (`delta_e < 0`).
  Todos os `cores` = `Block` com 32 colisões (o teto): são deslocamentos **na mesma altura da camada que acabou de ser
  impressa** (Z − topo = 0,0 em 81 de 96 colisões dos três `oficial-A`; o resto entre 0,04 e 0,2), dentro das 20 linhas
  depois de cada troca de ferramenta. Ou seja: a folga de 0,2 mm conta o próprio nível atual como "peça já impressa".
  Esse é o motivo provável dos falsos positivos [INFORMADO] e é o que a etapa "Trava" precisa tratar. Oficial-A,
  oficial-B e compilado dão o mesmo resultado em cada caso. Relatório completo, linha a linha:
  `/root/trabalho/motor-120/final/r1-relatorio.log` (servidor do laboratório).

### 12.4 Como foi testado (laboratório, sem impressora)

Roteiros em `/root/trabalho/motor-120/` (cópias adaptadas; os originais dos outros não mudaram): `rodar-tudo.sh`
(bateria inteira), `teste-catch.sh` (compila um `tests/slic3rutils/*.cpp` com as opções do alvo `slic3rutils_tests` do
build `teste-fisico`, sem o PCH, e roda), `objeto-gui.sh` (um `.cpp` de `src/slic3r` em objeto), `tela-flashforge.js`
(abre `dispositivo.html` no Chromium sem o programa, com uma Flashforge falsa imprimindo), `trad-todos.js`. Sintaxe com
`/root/trabalho/sintaxe-120-motor.sh` (`FilunaChaves.cpp` com o 2º argumento `FilunaManutencao.cpp`, porque o build
`teste-fisico` não tem esse arquivo).

| Teste | Resultado |
|---|---|
| Sintaxe `FilunaDispositivos.cpp`, `FilunaChaves.cpp` | sem erro (rc=0) |
| `[FilunaControles],[FilunaEixos]` | All tests passed (216 assertions in 5 test cases) |
| `[FilunaGCodeSafety]` com `FILUNA_CASOS_U1` | All tests passed (36 assertions in 11 test cases) |
| `[FilunaGCodeSafety]` sem a variável | 11 casos: 10 passaram, 1 pulado (M1); 24 assertions |
| `[U1Relatorio]` (à mão) | 18 arquivos relatados (12.3) |
| `dispositivo-controles.test.js` | 24 conferências, tudo certo |
| `autoajuda`, `detetive`, `moeda`, `i18n` (testes que já existiam) | tudo certo |
| `scripts/filuna-i18n/testar.js` | 4648 frases, 606 padrões; 0 frases que não voltam iguais |
| Faltando tradução (`extrair.py --faltando`) | 1597 (igual ao de antes; limite 1597) |
| `autoajuda_cobertura.py --verificar` | ok: tudo coberto nos 3 idiomas |
| Tela, chave desligada | HTML do cartão da Flashforge **idêntico** ao da 2.5.119 |
| Tela, chave ligada | painel só com "Não existe nesta impressora: …" (11 itens); nenhum botão `data-ctl`; Pausar e Cancelar impressão presentes |

### 12.5 O que NÃO foi testado

- O programa inteiro não foi compilado nem aberto; `slic3rutils_tests` completo e `ctest` não rodaram (o laboratório
  compila só os arquivos de teste e liga com o Catch2).
- `FilunaChaves::motor_unico()` lendo o servidor de verdade; o site ainda precisa conhecer a chave `motor_unico`.
- `controle()` e `card()` só passaram pela checagem de sintaxe e pelos testes das funções puras que eles chamam (não
  há teste de unidade com `MachineObject`).
- Nenhuma impressora real: o teste real antes do estável segue o da E1 (Flashforge, PrusaLink e CC1 com alguém
  presente). A tela foi vista só no Chromium de laboratório, não no WebView do programa.

---

## 13. Juntar a tela (2.5.120)

Escrita **antes** de programar (regra do dono: função nova só compila depois de documentada). Junta na tela única os
pedidos que os nove agentes de marca deixaram em `FILUNA/MARCAS/*.md`. Ramo `filuna/2.5.120-junta-tela`, base
`4ff1e4e5c4` (motor + 9 marcas + #19). Nenhum comando vai a impressora real; tudo foi provado no laboratório (13.10).

**Chave.** Tudo que muda a tela ou o caminho dos controles fica atrás de `motor_unico` (desligada = igual à 2.5.119,
byte a byte no cartão e no `controle()`). **Fora da chave** (vale com 0 e com 1): o filtro do que vai ao site (13.7,
plano E1b), o token da Kobra X fora do `conexao_json` (13.7), o IP de exemplo da Creality no envio (13.8), o
acompanhamento ao vivo que deixa de misturar resposta com relatório (13.6), o roteamento da Elegoo e o vínculo do
agente por modelo (13.1) e a preparação só com a impressora ligada (13.5, item 6). Motivo: são correções de erro que
não mostram botão novo nem mandam comando novo.

### 13.1 Roteamento por modelo (`agente_da_marca`)

Regra (função pura `Filuna::Tela::agente_da_marca(modulo, modelo)` em `Utils/FilunaTelaRegras.hpp`, usada por
`GUI/FilunaDispositivos.cpp`):

| Modelo Elegoo (nome do perfil, sem espaço no fim) | Agente |
|---|---|
| contém `CC2`, ou contém `Centauri` e termina em `2` (Centauri 2, Centauri Carbon 2) | `filuna_elegoo_cc2` |
| outra `Centauri` (Centauri, Centauri Carbon) | `filuna_elegoo_sdcp` |
| `Neptune 4`, `Neptune 4 Pro/Plus/Max`, `OrangeStorm Giga` | `moonraker` (Klipper) |
| Neptune 1/2/2D/2S/3/3 Pro/3 Plus/3 Max/X e o resto | `orca` (sem rede: a tela não mostra controles) |

As outras marcas seguem a tabela `AGENTE` de sempre. `modulo_do_agente(agente, modelo)` faz o caminho de volta (o
`moonraker` de uma Neptune 4 é da Elegoo), usado ao abrir o cartão (`ativar_marca_de`) e ao cadastrar.

**Achado "um agente por fabricante" — corrigido.** `filuna_agente_<Fabricante>` guardava um agente só por marca: com
uma Centauri Carbon e uma Neptune 4, a última instalada valia para as duas quando o perfil era trocado pela aba
Preparar. Agora o Filuna grava também `filuna_agente_<Fabricante>_<printer_model>` (por modelo) e
`GUI_App::resolve_printer_agent_id` lê primeiro o do modelo do perfil ativo e, se não houver, o do fabricante (como
antes). É seguro: só acrescenta uma consulta; quem só tem a chave antiga continua igual.

Caminho de uso: Dispositivos › Adicionar impressora › Elegoo › Neptune 4 Pro → `preparar` grava as duas chaves e liga o
agente Klipper; abrir o cartão de uma CC1 depois troca para o SDCP sem perder o vínculo da Neptune.

### 13.2 Lista de controles por agente (só com a chave)

`Utils/FilunaControles.hpp`. `CONTROLES_HONESTOS` passa a ser:

| Agente | Controles (`dispositivos.controle`) | Só imprimindo |
|---|---|---|
| `filuna_prusalink` | arquivos | — |
| `filuna_elegoo_sdcp` (CC1, Centauri) | bico, mesa, luz, ventilador, ventilador_aux, ventilador_caixa, velocidade, arquivos | velocidade |
| `filuna_flashforge_lan` | a lista do próprio agente pelo `/detail` (`FilunaFlashforgeAgent::controles_existentes`): AD5X, 5M e 5M Pro diferentes | ventilador, ventilador_caixa, velocidade |
| `crealityprint` | bico, mesa, home, mover, extrudar, recuar, luz, ventilador, ventilador_aux, ventilador_caixa, velocidade, emergencia | — |
| `qidi` | comuns do Klipper (bico, mesa, home, mover, ventilador, velocidade, emergencia) + `FilunaQidi::controles_proprios(modelo)` (luz, ventilador_aux, ventilador_caixa, camara conforme o modelo) + extrudar/recuar se o Klipper tiver `extruder` | — |
| `snapmaker`, `moonraker` | comuns do Klipper + o que `capacidades_filuna()` achar no Klipper conectado (luz, ventilador_caixa, ventilador_aux; extrudar e recuar se houver `extruder`) | — |
| `filuna_elegoo_cc2` | igual à E1 (sem extrudar, recuar e pular peça: a CC2 não tem) | — |
| `filuna_anycubic_lan` | igual à E1 | velocidade |
| `orca` (sem rede) | nenhum | — |
| Bambu (`filuna_bambu_lan`, `bbl`) | padrão do programa (sem entrada; igual à E1) | — |

`TODOS` (o que a tela desenha e a linha "Não existe nesta impressora") ganha `extrudar` e `recuar`. `camara` não entra
em `TODOS`: só aparece onde existe (Qidi), para a linha não ficar comprida em todas as marcas.

Listas que dependem da impressora conectada entram por `Extras` (`lista_do_cartao(agente, cores, imprimindo, honesto,
extras)`): `substitui` (Flashforge) ou `acrescenta` (Klipper e Qidi). Sem a chave, `Extras` é ignorado.

### 13.3 Controle com resposta real (só com a chave)

`GUI/FilunaDispositivos.cpp`, `controle()`:

1. Cada pedido ganha um número único (`pedido`, ex. `fil17-1734800000`), que vai junto no `{"filuna": …}` e no
   `sequence_id` do `gcode_line`.
2. Controles `{"filuna": …}` vão por `o->get_agent()->send_message(dev, json, 1, 0)` — **nunca** `publish_json`, que
   abre a janela do Orca com −7010. O `gcode_line` do Klipper também (mesmo motivo).
3. Extrudar, recuar e aquecer a câmara (> 0 °C) exigem `"confirmado": true`; sem isso a resposta é
   `{"erro":"Confirme antes…","precisa_confirmar":true}` e nada sai.
4. Resposta imediata: `{"ok":true,"pedido":id,"esperando":true,"prazo_s":n}` quando o agente responde depois
   (Klipper, Qidi, Creality, CC2, Flashforge "conferindo"); `{"ok":true,"estado":"feito","texto":"Feito."}` quando
   o agente já esperou (CC1/SDCP, PrusaLink, Flashforge HTTP); `{"erro": motivo}` em português, **sem número de
   código** (o número vai só para o registro).
5. Ação nova **só leitura** `dispositivos.resultado` (`{dev_id, pedido, tipo}`), em `GUI/FilunaPanel.cpp`, que lê:
   Klipper/Qidi `MoonrakerPrinterAgent::resultado_do_pedido`; Creality `CrealityPrintAgent::ultimo_resultado` (controles
   próprios) ou `resultado_do_pedido` (G-code); CC2 `FilunaElegooCC2Agent::resultados`; Flashforge
   `FilunaFlashforgeAgent::resultado_de`; CC1 `FilunaElegooSDCPAgent::resultado_de`; PrusaLink `ultimo_resultado`.
   Tudo passa por `Filuna::Tela::resultado_*` (`Utils/FilunaTelaRegras.hpp`), que devolve sempre
   `{"estado", "texto", "fim"}` com `estado` ∈ esperando, feito, enviado, recusou, incerto, sem_resposta,
   sem_conexao, nao_existe.
6. Bambu: os comandos continuam pelos `command_*` do programa e a tela diz "Comando enviado" (a resposta real da
   Bambu pela tela é da E3, ainda não ligada; o agente já guarda a resposta).
7. Prazo da tela: `prazo_s` = prazo do agente + 2 s (Klipper: `prazo_do_gcode`, 120 s para home; CC2: `prazo_ms` do
   controle; Flashforge: 12 s, ou 45 s pela porta 8899; Creality G28: 180 s).

Tela (`web/dispositivo.html` + `web/dispositivo-controles.js`): com `esperando`, mostra "Pedido enviado — esperando a
impressora…" e pergunta `dispositivos.resultado` a cada 1 s até `fim` ou `prazo_s`; mostra "Feito.", "Enviado. A
impressora não confirma quando termina.", "A impressora recusou: <motivo>" ou "A impressora não respondeu. Confira
na tela dela.". Antes de extrudar/recuar e de aquecer a câmara, pergunta com o nome da impressora. Qidi X-Max 4:
aviso "Nesta impressora, ligar o ventilador da câmara desliga o aquecimento da câmara." (campo `aviso_controles` do
cartão). Linha "Só durante uma impressão: …" quando há mais de um controle nessa situação.

Caminhos de uso: abrir o cartão da impressora ativa › Controles da impressora › (Aquecer, Zerar, X+, Luz, Extrudar
10 mm, Câmara…) › a frase embaixo do painel muda de "esperando" para o resultado.

### 13.4 Bambu: sinal do mover nas i3 e passos (só com a chave)

O agente segue o painel da Bambu, que inverte Y e Z em máquina que não é CoreXY (A1, A1 mini, A2L). A tela usa a
coordenada da máquina ("Z +" afasta bico e mesa, igual ao Klipper). Com a chave, `controle()` desfaz a inversão:
`Filuna::Tela::distancia_bambu(eixo, d, core_xy)` = `-d` para Y/Z em i3. Resultado: na A1, "Z +" manda `G1 Z-…` ao
agente, que inverte de novo → `G1 Z+10` → **o bico sobe**. **[CONFERIR COM IMPRESSORA REAL]** numa A1 ou A1 mini com
alguém presente. Com `xyz_ctrl` (fun bit 38) a impressora só anda 1 ou 10 mm: o cartão manda `passos_mover = [1, 10]`
e a tela tira o 50 mm. `resources/printers/N10.json` (H3C, CoreXY) copiado do Bambu Studio (AGPL-3.0, commit
`9d78c04efd`).

### 13.5 Câmera (só com a chave, salvo o item 6)

1. `camera_do_agente`: com a chave, marca FLV quando `ajustes.camera_tipo == "flv"` (tipo verificado pelos bytes no
   agente Anycubic; a Kobra X entrega FLV em `/live/<código>`, sem `/flv`) e manda `camera_tipo` ao cartão.
2. A tela escolhe o tocador por `camera_tipo` (`flv` → tocador FLV; `mjpeg`/`jpeg` → imagem); sem o campo, a regra
   antiga.
3. Flashforge 5M Pro: o endereço `http://<ip>:8080/?action=stream` que o agente informa vira câmera MJPEG pelo repasse
   local (`camera_tipo = mjpeg`); a preparação da tela liga o vídeo (`camera`, só na 5M/5M Pro) uma vez.
4. Bambu fora da impressora ativa (acompanhamento ao vivo): o repasse local é registrado com o IP e o código que o
   ao vivo já guarda; o cartão da lista recebe `camera_repasse` (JPEG, porta 6000) ou `camera_flv` (RTSPS). O código
   nunca vai para a página nem para o site. Entra depois do filtro 13.7.
5. Não muda: Creality WebRTC, Bambu da ativa, Detetive.
6. **Fora da chave:** a preparação ao abrir o cartão (`prepararImpressora`) só começa com `v.ligada` (pedido C da
   Anycubic): a luz não sai durante o aperto de mão.

### 13.6 Acompanhamento ao vivo (`GUI/FilunaAoVivo.cpp`, fora da chave)

- `ao_receber`: mensagem `print` com `result` que não é `push_status` é resposta de comando e **não** entra no
  relatório.
- Bambu ao vivo: `FilunaBambuLanAgent::set_on_resposta_fn` ligado; o resultado vai só para o registro (grupo, comando,
  resultado e motivo, sem IP nem série). A tela ainda não comanda a impressora não ativa (E2).

### 13.7 O que sai do computador para o site (E1b, fora da chave)

Função pura `Filuna::para_o_site(json)` + `Filuna::mascarar_texto(texto)` (`Utils/FilunaParaOSite.hpp`):

- tira as chaves: `ip`, `ip_addr`/`ipAddr`/`ip_address`, `dev_ip`, `host`, `print_host`, `mac`/`macAddr`, `codigo`,
  `access_code`, `checkCode`, `password`, `senha`, `token`, `api_key`, `camera_url`, `camera_repasse`, `camera_flv`,
  `rtspUrl`/`rtsp_url`, `flv_url`, `stream_url`, `cameraStreamUrl`, `urls`, `sn`, `serial`, `serialNumber`,
  `MainboardID`, `flashRegisterCode`, `polarRegisterCode`, `location`;
- em todo texto que sobra: `/live/<x>` → `/live/***`; `token=`, `s=`, `sign=` → `***`; o endereço de
  `http(s)://`, `rtsp(s)://`, `mqtts://` → `<ip>`; IP solto (quatro números sem zero à esquerda) → `<ip>`; MAC →
  `<mac>`;
- mantém `camera` (sim/não), `camera_tipo` e `dev_id` (o site precisa dele para achar a impressora no Raio X; ele já
  chega ao site pela sincronização). `dev_id` com IP (`ip-192.168.…`) sai mascarado.

Usado em: Raio X (`FilunaDiagnostico::registrar`), Autoverificação (`enviar_relatorio`), diagnóstico do programa
(`FilunaManutencao::diagnostico`, inclusive o fim do registro) e Detetive.

**Sincronização da conta: fica fora** (decisão do dono, seção 11). `conexao_json` continua com IP e código; só passa
por `Filuna::para_a_conta(json)`, que tira qualquer texto com `/live/` (o token do vídeo da Kobra X nunca é guardado).

### 13.8 Envio da Creality com IP de exemplo (`FilunaImpressao::host_da_conectada`, fora da chave)

`Filuna::Tela::print_host_vale(host, perfil_de_sistema, editado)`: o `print_host` do perfil só vence a impressora
conectada quando não está vazio, **não** é o IP de exemplo `172.23.209.71` e não é o de um perfil de sistema sem
edição. Caso: Creality Hi e Ender-3 V3/V3 Plus 0.8 mandavam para o IP de exemplo e o envio falhava por tempo.

### 13.9 Linhas mexidas em agentes de marca (pedido exigiu)

- `Utils/QidiPrinterAgent.cpp`: o `gcode_line` dos controles próprios usa o `pedido` da tela como `sequence_id`
  (antes `"0"`), para `resultado_do_pedido` achar o resultado. 1 linha.
- `Utils/CrealityPrintAgent.cpp`, `send_gcode_async` (trecho pedido em `klipper-snapmaker.md` 2.3): quando quem pediu
  quer o motivo (`RetornoDetalhado`), entrega o motivo do resultado da Creality em vez de só sim/não.

- `GUI/GUI_App.cpp`, `resolve_printer_agent_id` (não é agente de marca; registrado aqui por ser fora da lista da
  tela): lê primeiro `filuna_agente_<Fabricante>_<printer_model>` e, sem ele, o vínculo antigo por fabricante.

### 13.10 Testes desta etapa

Ver seção 15 (resultado). Planejados: sintaxe de cada `.cpp`; Catch2 `test_filuna_tela.cpp` (roteamento, listas por
agente, sinal do eixo, resultado, prazo, `print_host_vale`, `para_o_site`/`para_a_conta`) e `test_filuna_controles.cpp`
atualizado; JS (`dispositivo-controles.test.js` e os outros), i18n, autoajuda; tela no Chromium de laboratório com a
chave desligada (cartão igual ao da 2.5.119) e ligada (Flashforge, CC2, Klipper); ponta a ponta com impressoras falsas
dos laboratórios pelos agentes reais + `resultado_*`, sem o programa inteiro.

## 14. Trava da U1 corrigida (etapa "Trava", 2.5.120)

Documentado **antes** de programar (regra do dono). Base: relatório R1 e regra proposta A–D em
`FILUNA/MARCAS/klipper-snapmaker.md` (seções 5.1–5.6) e achados S1/M1/R1 da seção 12.3.

### 14.1 Em palavras simples

- **Problema 1 (falso alarme):** a trava de hoje recusa G-codes **oficiais** da Snapmaker com mais de uma cor (e um
  cubo de uma cor, o 076). O motivo: depois de cada troca de ferramenta, o fatiador oficial passa o bico **na mesma
  altura** (ou 0,1–0,2 mm acima) da camada que outro bico acabou de fazer, e a trava conta isso como batida. Não é
  batida: o bico não desce para dentro da peça. Cliente com U1 não consegue imprimir peça de várias cores.
- **Problema 2 (deixa passar):** a trava de hoje só olha 20 linhas depois de cada troca de ferramenta e o fim da peça.
  Um deslocamento baixo no meio da peça (S1, M1, M2) ou uma descida só em Z para dentro da peça (S7) **passa**.
- **Problema 3 (Farm sem trava):** a Farm manda para a U1 pelo agente (`start_local_print` / `FilunaAoVivo::imprimir`),
  sem conferir nada.
- **Correção:** a regra nova confere **todo** deslocamento depois que a peça começa, e só chama de batida quando o bico
  passa **abaixo** do que já foi impresso (mais de 0,05 mm). A mesma conferência passa a valer no Imprimir e na Farm, e
  um projeto 3MF é conferido pelo G-code da placa que vai dentro dele (antes era recusado).

### 14.2 Regra nova (A–D) e por quê

Em `src/slic3r/Utils/FilunaGCodeSafety.hpp`, escolhida por `Policy::regra` (`Regra::Antiga` = exatamente a de hoje;
`Regra::Nova` = A–D). A regra antiga fica no código, sem mudar uma linha do comportamento, para a chave poder voltar.

| | Regra antiga (até a 2.5.119) | Regra nova | Por quê |
|---|---|---|---|
| A — depois de `T<n>` | a posição X/Y continua a de antes | X/Y ficam **desconhecidos** até o próximo X/Y absoluto | a cabeça da U1 vai buscar a ferramenta no suporte; o caminho de verdade não está no G-code |
| B — o que é conferido | só deslocamentos em "trecho crítico" (20 linhas depois de `T<n>`, a cauda final, 25 linhas depois de purga final) | **todo** deslocamento depois da primeira extrusão da peça, e também a **descida só em Z** | S1, S7, M1 e M2 passavam sem conferir; numa peça de uma cor nada era conferido |
| C — o que é batida | bico até 0,2 mm **acima** do topo (`Z <= topo + 0,2`), sem olhar as pontas (4 %) do caminho | bico **abaixo** do topo já impresso: `Z < topo − 0,05`, em todos os pontos do caminho | passar rasante na altura da camada ou com Z-hop por cima não bate (R1: 1.016 alarmes por arquivo, nenhum abaixo do topo) |
| D — chegada vinda de posição desconhecida | não conferida | confere o **ponto de chegada** (X/Y/Z) | depois de `T<n>`, chegar direto dentro da peça (S6) |

O que **não** muda: limite de 50 MB, arcos G2/G3, volume de 270 mm (aviso = envio recusado), torre de limpeza fora
do mapa da peça, limpeza com recuo na mesma linha, o G-code **nunca é alterado**.

Limites que continuam (escritos para o cliente não achar que a trava vê tudo): não conhece o desvio de Z de cada
ferramenta (calibração da U1) nem o que as macros da U1 fazem por dentro; passar rasante na altura da camada depois da
troca **não** é bloqueado (é o comportamento normal do fatiador oficial — dúvida para a impressora real: deixa marca?).

### 14.3 Chave `filuna_u1_regra`

- Lista `CONHECIDAS` de `GUI/FilunaChaves.cpp`, lida como a `motor_unico` (guardada num `std::atomic`, lida ao abrir o
  programa, ao trocar de conta e quando chega a resposta do servidor; nenhum envio relê no meio).
- **Valores:** `0` (falso) = regra de hoje (antiga); `1` (verdadeiro) = regra nova. O servidor pode mandar booleano,
  `0`/`1` ou `"antiga"`/`"nova"`.
- **Padrão quando o servidor não responde ou não manda a chave: regra NOVA.** Diferente das outras chaves (que ficam
  desligadas sem resposta), porque a regra de hoje **bloqueia impressão oficial** (todo G-code de várias cores da U1) e
  deixa passar batida de verdade (S1, S7, M1, M2). A regra nova pega tudo que a antiga pegava nos casos de batida
  (S2, S3, S6) e mais. Risco que fica: a regra nova confere mais deslocamentos e pode recusar um G-code de outro
  fatiador que passe baixo por cima da peça; nesse caso a recusa diz a linha e a altura, e a chave em `0` volta à
  antiga por conta, sem nova versão. Por isso a resposta guardada do servidor **só vira `0` quando o servidor manda a
  chave** (uma resposta sem a chave não desliga a regra nova).
- **Site:** quando o site passar a conhecer a chave, o padrão dela tem que ser `todos` (= regra nova); `nenhum` = todo
  mundo volta à regra antiga.
- **Teste interno sem o servidor:** `filuna_chaves_local = {"filuna_u1_regra": false}` (antiga) ou `true` (nova).
- Independente de `motor_unico` (seção 6.2). Independente da opção do cliente `filuna_u1_conferencia` (desligar a
  conferência), que continua valendo nos dois caminhos.

### 14.4 Função única e caminhos de uso

`Filuna::Safety::conferir_envio(modelo, caminho, conferir, use_3mf, regra, placa, ler_placa)` →
`Conferencia {decisao, conferido, texto, codigo, relatorio}`. Só confere quando o modelo é `Snapmaker U1` e `conferir`
está ligado; fora disso libera sem ler o arquivo. `texto` é a mensagem ao cliente; `codigo` só vai para o registro.
`Filuna::Safety::enviar_conferido(..., enviar)` chama `conferir_envio` e só chama `enviar()` quando libera (é o que a
Farm usa, e é o que o teste prova).

| Caminho | Onde | Modelo usado | Arquivo conferido |
|---|---|---|---|
| **Imprimir** (botão Enviar, Klipper/Moonraker, inclusive impressora conectada sem host) | `Utils/PrintHost.cpp`, `PrintHostJobQueue::upload_job`, antes do envio (linha de trabalho do envio, fora da tela) | `job.filuna_effective_printer_model` (perfil do Plater, como antes; o `Plater.cpp` não é desta etapa) | o `.gcode` que vai subir |
| **Imprimir com 3MF** (`use_3mf` no perfil: `.gcode.3mf`) | idem | idem | o `Metadata/plate_<n>.gcode` de dentro do 3MF (`n` = `plateindex`; se não houver, o único `plate_*.gcode`). **Antes: recusado sempre.** O 3MF que sobe não muda. Sem G-code da placa: recusa com motivo |
| **Farm, impressora selecionada** | `GUI/FilunaImpressao.cpp`, `farm_imprimir_mesa`, em volta de `net->start_local_print` | o **do cadastro** da impressora (`FilunaDispositivos::cadastro_de` + `filuna_db`), lido na linha da tela; sem cadastro, o `printer_model` do perfil usado para fatiar a mesa | o `plate_1.gcode` fatiado da mesa (a Farm sempre manda G-code, inclusive de projeto 3MF: o fatiador sem tela extrai a placa) |
| **Farm, impressora ao vivo** (não é a selecionada) | idem, em volta de `FilunaAoVivo::imprimir` | idem | idem |
| Imprimir pelo cartão das marcas `filuna_*` (`FilunaImpressao.cpp:794`) | não muda | — | a U1 usa o agente `snapmaker`, que não é `filuna_*`: a U1 nunca passa por aí |

A conferência da Farm roda na linha de trabalho da Farm (fora da tela); só o modelo do cadastro e a chave são lidos na
linha da tela (`na_janela`). `FilunaAoVivo::imprimir` não muda (a Farm é a única que chama, e confere antes); o resto
do `FilunaAoVivo.cpp` é de outro agente.

Quando a Farm recusa, **nada vai para a impressora**; o texto da recusa segue o mesmo caminho dos outros motivos da Farm
(`farm_avisar`: aviso "Farm: …" no programa e, com a janela escondida, no canto da tela; registro de diagnóstico
`farm`), e a mesa não é tentada de novo por 10 minutos (`g_farm_recusadas`).

### 14.5 Mensagens ao cliente (português simples, sem número de código)

- **Batida:** "Envio cancelado para proteger a impressora: na linha L do G-code (altura Z mm), o bico passaria por
  dentro de uma parte da peça que já foi impressa (que chega a T mm) e poderia bater nela. O arquivo não foi alterado.
  Fatie de novo com \"Levantar Z\" ligado ou afaste as peças, e envie de novo."
- **Fora da área de 270 mm:** linha e altura, revisar "Levantar Z" e posição; como desligar a conferência.
- **Não deu para conferir:** o motivo em palavras (vazio ou mais de 50 MB, arco sem centro, nenhuma peça, arquivo não
  abriu, 3MF sem o G-code da placa) e como desligar a conferência.
- O código (`GCODE_TRAVEL_CROSSES_ALREADY_PRINTED_PART` etc.) vai só para o registro, com a regra usada.

### 14.6 Testes (laboratório, sem impressora)

Em `tests/slic3rutils/test_filuna_gcode_safety.cpp` (tag `[FilunaGCodeSafety]`): S1–S7, F1–F3 com a regra nova;
os mesmos com a regra antiga (fotografia de hoje); M1/M2 e os 18 oficiais com `FILUNA_CASOS_U1`; `conferir_envio`
(U1/não U1/desligada/arquivo/3MF) e `enviar_conferido` (a Farm não envia quando bloqueia). Resultados na seção 14.7.

### 14.7 Resultado dos testes (21/12/2026, laboratório, sem impressora)

Roteiros em `/root/trabalho/lab-120-snapmaker/trava/` (servidor do laboratório): `teste-catch.sh` (o mesmo do
`motor-120`, apontando para este worktree: compila o teste com as opções do alvo `slic3rutils_tests`, sem o PCH),
`leitor/montar.sh` (o `leitor_do_programa()` **de verdade**, extraído do `PrintHost.cpp`, com miniz),
`farm_chama_trava.py` (prova de que todo envio da Farm passa pela conferência).

| Teste | Resultado |
|---|---|
| Sintaxe `PrintHost.cpp`, `FilunaImpressao.cpp`, `FilunaChaves.cpp` | rc=0 nos três |
| `[FilunaGCodeSafety]` com `FILUNA_CASOS_U1` | All tests passed (196 assertions in 20 test cases) |
| `[FilunaGCodeSafety]` sem a variável | 20 casos: 18 passaram, 2 pulados (M1/M2 e os 18 oficiais); 88 assertions |
| R1 (`[U1Relatorio]`), 18 arquivos | regra nova: Pass 18, Warn 0, Block 0, Review 0 (deslocamentos conferidos: 073 cubo 2.370, 073 cores 9.049, 075 cubo 453, 075 cores 1.786, 076 cubo 461, 076 cores 1.756 — iguais ao laboratório da seção 5.4). Regra antiga: Pass 6, Block 12, **saída idêntica, byte a byte, à do relatório R1 de antes** (`motor-120/final/r1-relatorio.log`) |
| Sintéticos, regra nova | S1, S2, S3, S6, S7 = Block (linhas 35, 36, 36, 35, 36); S4 = Pass; S5 = Review; F1, F2, F3 = Pass |
| Sintéticos, regra antiga (chave 0) | S1 Pass, S2 Block, S3 Block, S4 Pass, S5 Review, S6 Block, S7 Pass, F1–F3 Block (linha 37) — o comportamento de hoje |
| M1 e M2 nos 073/075/076 | regra nova: Block apontando para a linha inserida; regra antiga: não aponta (como hoje) |
| `conferir_envio` / `enviar_conferido` | não U1 e conferência desligada liberam sem ler; U1 com batida não chama o envio; mensagem com "na linha 35 do G-code (altura 0,50 mm)" e "chega a 1,00 mm", sem `GCODE_`; 3MF conferido pela placa pedida; 3MF sem o G-code da placa recusa com motivo |
| Leitor do programa (miniz real) | nome com acento ("Caneca São João - mesa 1.gcode") lido; 3MF com duas placas lê a pedida e recusa a que não existe; 3MF de uma placa lê essa; 3MF sem G-code recusa; batida dentro do 3MF = Block linha 35 — 9 de 9 |
| Farm chama a conferência | `FilunaAoVivo::imprimir` e `start_local_print` só dentro de `enviar_conferido`; nenhum envio fora; conferência antes de marcar o envio; `FilunaAoVivo::imprimir` só tem a Farm como chamador — 7 de 7 |

Não testado: o programa inteiro não foi compilado nem aberto; `slic3rutils_tests` completo não foi ligado; a chave
`filuna_u1_regra` lida do servidor de verdade (o site ainda não conhece a chave: sem ela vale a regra nova); a Farm
rodando de verdade (só a prova estática e a função pura); nenhuma impressora real.

### 14.8 Precisa de impressora real (alguém presente)

1. Snapmaker U1, **peça simples** (uma cor) pelo **Imprimir** e pela **Farm**: o envio passa, a impressão começa.
2. U1, **peça de 4 cores** (o 073 ou 075 "cores") pelo Imprimir e pela Farm: o envio passa (antes era recusado). Olhar
   a passagem rasante depois de cada troca de ferramenta: **deixa marca na peça?** Se deixar, a resposta é ligar
   "Levantar Z" no perfil, não mudar a trava.
3. U1 com perfil `use_3mf` (envio `.gcode.3mf`) pelo Imprimir: conferido e enviado (antes era recusado).
4. Uma recusa de verdade (G-code de laboratório com S1, **sem imprimir**: só ver que o envio é cancelado e a mensagem).

## 15. Resultado do "juntar a tela" (21/12/2026, laboratório)

O que foi feito (ramo `filuna/2.5.120-junta-tela`, base `4ff1e4e5c4`):

| Item | Onde | Chave `motor_unico` |
|---|---|---|
| Elegoo pelo modelo (CC2 / SDCP / Klipper / sem rede) e vínculo por modelo | `Utils/FilunaTelaRegras.hpp`, `GUI/FilunaDispositivos.cpp` (preparar, ativar_marca_de, estado), `GUI/GUI_App.cpp` | fora |
| Listas de cada marca + Extras (Flashforge pelo `/detail`, Qidi pelo modelo, Klipper pelas capacidades) | `Utils/FilunaControles.hpp`, `card()` | dentro |
| `controle()` com número de pedido, `send_message`, confirmação, resposta real; `dispositivos.resultado` | `FilunaDispositivos.cpp` (`controle_honesto`, `resultado`), `FilunaPanel.cpp` | dentro |
| Sinal do mover da Bambu i3 e passos 1/10 mm com xyz_ctrl | `controle_honesto`, `card()` | dentro |
| `camera_tipo` (Kobra X FLV em `/live/`), câmera MJPEG da 5M Pro, câmera da Bambu ao vivo | `camera_do_agente`, `card()`, `FilunaAoVivo::estado_de` | dentro |
| Preparação só com a impressora ligada | `dispositivo.html` | fora |
| Resposta de comando fora do relatório ao vivo; resposta da Bambu ao vivo só no registro | `FilunaAoVivo.cpp` | fora |
| Filtro do que vai ao site (Raio X, Autoverificação, diagnóstico, Detetive); conta sem o token da Kobra X | `Utils/FilunaParaOSite.hpp` + 4 chamadas, `salvar_autoconfig` | fora |
| IP de exemplo da Creality não vence a impressora conectada | `FilunaImpressao::host_da_conectada` | fora |
| Qidi: `sequence_id` = pedido (1 linha); Creality: motivo no `RetornoDetalhado` | `QidiPrinterAgent.cpp`, `CrealityPrintAgent.cpp` | — |
| `N10.json` (H3C) | `resources/printers/` | — |

Testes (saídas em `/root/trabalho/tela-120/final/` no servidor):

- Sintaxe (`sintaxe-120-junta-tela.sh`), rc=0 em: FilunaDispositivos, FilunaPanel, GUI_App, FilunaImpressao,
  FilunaManutencao, QidiPrinterAgent, CrealityPrintAgent; FilunaAoVivo, FilunaDiagnostico, FilunaAutoverificacao e
  FilunaDetetive com as opções do alvo de FilunaDispositivos (eles são mais novos que o build `teste-fisico`).
- Catch2: `test_filuna_tela` — 198 conferências em 7 casos, tudo certo; `test_filuna_controles`
  (`[FilunaControles],[FilunaEixos]`, atualizado para TODOS com 13 itens e N10) — 197 conferências em 5 casos, tudo certo.
- JS: `dispositivo-controles.test.js` 72 conferências; autoajuda, detetive, moeda, papelaria-kits, i18n.test.js e
  `scripts/filuna-i18n/testar.js` (4771 frases, 615 padrões) sem falha; `autoajuda_cobertura.py --verificar` "ok: tudo
  coberto nos 3 idiomas". `extrair.py`: nenhuma frase nova sem tradução (1616 faltando antes e depois; o script leva
  mais de 10 min por causa de `terminal/xterm.js` e `ia/ort/ort.wasm.min.js`, já da base — no laboratório esses três
  arquivos de terceiros foram pulados só na medição).
- Tela no Chromium de laboratório: chave desligada — cartões Flashforge, CC2 e Klipper com o `dispositivo.html` da base
  e o novo: saída **idêntica**. Chave ligada — Flashforge 5M Pro (extrudar pede o 2º clique, "esperando", "Feito.",
  câmera MJPEG como imagem, prep liga a câmera uma vez), CC2 (recusa com motivo, sem número), Klipper/U1 (X+ recusado
  "Zere os eixos antes"), Qidi X-Max 4 (aviso da câmara, confirmação ao aquecer, "não respondeu"), Bambu A1 (só 1 e
  10 mm; "Comando enviado"); preparação não abre com a impressora desligada. Nenhum erro de página.
- Ponta a ponta sem o programa inteiro: agente Klipper real + Moonraker falso (home feito; mover e extrudar recusados
  com o motivo do Klipper; luz "não existe"; porta fechada "não está conectada") e agente CC2 real + CC2 falsa (luz
  feito, bico recusado com motivo, mesa sem resposta, velocidade incerto): "PROVA OK" nos dois.

Fica para a impressora real: sinal do Z na A1/A1 mini **[CONFERIR]**; prazos de cada marca; câmera da 5M Pro ligada pela
preparação; X-Max 4 aquecendo a câmara; Kobra X FLV em `/live/`; Neptune 4 pelo Moonraker; Creality com o motivo do
Moonraker. Não ligado: resposta real da Bambu na tela (E3); comandar a impressora não ativa (E2); Flashforge, SDCP e
PrusaLink ponta a ponta (só pela regra pura e pela tela de laboratório).
