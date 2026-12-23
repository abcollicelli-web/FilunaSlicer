# Elegoo Centauri Carbon 2 (e Centauri 2) no Filuna — agente `filuna_elegoo_cc2`

Data: 21/12/2026. Ramo `filuna/2.5.120-elegoo-cc2`. Plano geral: `FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md` (seções 3, 4, 8, 11).
Regra: [PROVADO] = visto no código ou no laboratório; [FONTE] = escrito no código oficial da Elegoo, sem teste nosso;
[SUPOSIÇÃO] = não provado. Nenhum comando foi mandado a impressora real.

## 0. Resumo em palavras simples

- **Resposta real** nos controles da CC2: cada botão agora vira um pedido numerado que fica "esperando" e passa para
  "feito", "a impressora recusou: <motivo>", "respondeu sem dizer se fez" ou "não respondeu em N s". A linha da tela não
  espera nada (no laboratório o envio segurou a linha por menos de 0,2 ms). Falta a tela **ler** esse resultado:
  pedido na seção 6 (arquivos que não são meus).
- **Imprimir arquivo que já está na impressora** agora espera a resposta dela (antes dizia "pronto" só por ter enviado).
- **Câmara**: a temperatura passa a ser lida (só leitura; a CC2 não tem aquecedor de câmara).
- **Centauri 2** (modelo do catálogo) usa o mesmo protocolo da CC2, mas o programa hoje a manda para o agente da CC1
  (SDCP) — conserto pedido na seção 6.
- **Extrudar/recuar 10 mm não existe** na CC2. Existem "carregar/retirar filamento no cabeçote" (Feed/Retreat), que é outra
  coisa e só entra depois de teste na impressora real.

## 1. Modelos

| Modelo do catálogo | Protocolo | Prova |
|---|---|---|
| Elegoo Centauri Carbon 2 | MQTT 1883 + HTTP `/upload` (este agente) | SDK aberto Elegoo-Link (Apache-2.0), `src/lan/adapters/elegoo_fdm_cc2/*` [FONTE]; CC2 do dono conecta [PROVADO pelo Detetive] |
| Elegoo Centauri 2 | **o mesmo** da CC2 | O mesmo adaptador do SDK trata "Centauri 2" (`elegoo_fdm_cc2_message_adapter.cpp:531-532` sem timelapse; `:1146` câmera opcional `chassis_camera.configured`) [FONTE]; o perfil `resources/profiles/Elegoo/machine/EC2/Elegoo Centauri 2 0.4 nozzle.json` é igual ao da CC2 (mesmo G-code com `M6211`, `host_type: elegoolink`) [PROVADO] |

Diferenças da Centauri 2 [FONTE]: sem timelapse; a câmera só existe se `external_device.chassis_camera.configured` = 1.

## 2. Resposta real dos controles (tarefa 1) [PROVADO no laboratório]

Antes: `send_message_to_printer` publicava e devolvia sucesso (`request()`), e a tela dizia "Comando enviado".

Agora (`src/slic3r/Utils/FilunaElegooCC2Agent.cpp`):

- `pedir_com_resposta` (`:366`) registra o pedido como "esperando" **antes** de publicar e devolve na hora; sem conexão
  devolve erro e o resultado fica "sem_conexao".
- `on_mqtt` (`:434`) casa a resposta `api_response` pelo `id` e grava o resultado (`registrar_resposta`, `:167`). A resposta
  de um controle (`{"error_code": N}`) não entra mais no estado mesclado da impressora.
- `resultados(dev_id)` (`:205`) devolve os 8 últimos, do mais novo ao mais velho:
  `[{"pedido", "controle", "estado", "motivo", "codigo"}]`. Estados: `esperando`, `feito`, `recusou`, `incerto`,
  `sem_resposta`, `sem_conexao`. O "sem resposta" é calculado na leitura, pelo prazo — **nenhuma linha nova**, nada
  trava. Resposta que chega depois do prazo ainda conta ("a resposta chegou depois do prazo").
- `motivo` é português simples, sem número; o número fica em `codigo` (para o registro/Raio X).
- Prazos (`prazo_ms`, `:98`): 15 s; zerar 50 s, mover 25 s, carregar/descarregar pelo Canvas 5 min, continuar 60 s
  (prazos que o aplicativo da Elegoo usa para a CC2) [FONTE].
- Pausar / continuar / parar (vindos do motor do Orca) também ganham resposta (`:794`). O "pedir tudo" (1002) não.
- Comandos do Orca que a CC2 não tem continuam ignorados em silêncio (`:787-790`): devolver erro abria a janela
  "controle não suportado" que travava o programa. Controle do Filuna desconhecido (ex.: `extrudar`) é recusado na hora.

Códigos de recusa (lista do SDK, `convertRequestErrorToElegooError`, e do pacote Elegoo Link) e o nosso texto:

| Código | Motivo na tela |
|---|---|
| 109 | Sem filamento. Coloque filamento e tente de novo. |
| 1000 | A impressora não aceitou o código de acesso… |
| 1001 | Esta impressora não conhece este comando… |
| 1003 | A impressora não aceitou o valor enviado… |
| 1009 | A impressora está ocupada agora… |
| 1010 | A impressora não está imprimindo, então este comando não vale agora. |
| 1012 / 1014 / 1017 / 1018 / 1021 / 1026 / 1036 | trabalho não achado / arquivo inválido / pen drive / arquivo não achado / falta nivelamento / precisa atualizar |
| outro | A impressora recusou o comando. Olhe a tela dela para ver o motivo. |

## 3. Tabela de capacidades (tarefa 2)

Fontes: SDK = `github.com/elegooofficial/Elegoo-Link` (commit ec2d226, Apache-2.0); PACOTE = `resources/web/elegoolink/lan_service_web/index.html`
(Elegoo Link embutido, licença não provada: **só lido**, nada copiado). "Real?" = precisa de impressora real para confirmar.

| Controle | Existe? | Método exato | Prova | Real? |
|---|---|---|---|---|
| bico | sim | 1028 `{"extruder": °C}` | SDK `message_adapter.cpp:122-135` (SET_TEMPERATURE); PACOTE enum TemperatureControl=1028; agente `:750` | sim (aquece) |
| mesa | sim | 1028 `{"heater_bed": °C}` | idem | sim (aquece) |
| camara | **só leitura** | estado `ztemperature_sensor.temperature` → `chamber_temper` | SDK `:1022-1030` lê como "chamber"; SET_TEMPERATURE só manda extruder/heater_bed; agente `:285-288` | sim (conferir o valor) |
| home | sim | 1026 `{"homed_axes": "xyz"}` | SDK `:100-108`; PACOTE (XYZHomeControl, prazo 50 s) | sim (move) |
| mover | sim | 1027 `{"axes": "x", "distance": mm}` | SDK `:110-120`; PACOTE (o app da Elegoo exige eixo zerado antes; prazo 25 s) | sim (move) |
| extrudar (10 mm) | **não** | — | nenhum método de extrusão por distância no SDK nem no PACOTE | — |
| recuar (10 mm) | **não** | — | idem | — |
| carregar (Canvas) | sim | 2001 `{"canvas_id", "tray_id"}` | PACOTE (LoadFilamenting=2001, prazo 5 min); agente `:770` | sim |
| descarregar (Canvas) | sim | 2002 `{"canvas_id", "tray_id"}` | PACOTE (UnloadFilamenting=2002, prazo 5 min); agente `:772` | sim |
| carregar/retirar no cabeçote (sem Canvas) | existe, **fora da tela** | 1024 Feed / 1025 Retreat, sem parâmetros | PACOTE (feed/retreat, prazo 5 min; textos "feedFailed"/"UnloadFilamentFailed"). Não é extrusão de 10 mm | sim, antes de entrar |
| luz | sim | 1029 `{"power": 0/1}` | PACOTE (LightSwitch); SDK comentário 1029; estado `led.status` | sim |
| ventilador (peça) | sim | 1030 `{"fan": 0-100}` | SDK `:137-164` ("model"→`fan`); PACOTE | sim |
| ventilador_aux | sim | 1030 `{"aux_fan": 0-100}` | idem ("aux"→`aux_fan`) | sim |
| ventilador_caixa | sim | 1030 `{"box_fan": 0-100}` | idem ("chamber"→`box_fan`; PACOTE "chassisFanSpeed") | sim |
| velocidade | sim | 1031 `{"mode": n}` | SDK `:166-174`; PACOTE (PrintSpeedControl) | sim (valores de `mode`) |
| pausar | sim | 1021 | SDK tabela `:1397`; PACOTE | sim |
| continuar | sim | 1023 | PACOTE (ResumePrint, prazo 60 s); SDK comentário | sim |
| parar | sim | 1022 | SDK `:1398`; PACOTE (CancelPrint) | sim |
| emergencia | sim | 1007 | PACOTE (UrgentStop) | sim (alguém presente) |
| pular_peca | **não** | — | nada no SDK nem no PACOTE (busca por skip/exclude/partSkip: 0) | — |
| arquivos | sim | 1044 `{"storage_media","offset","limit"}` | PACOTE (GetFileList); agente `:760` | sim (só leitura) |
| camera | sim | 1042 → `url`; MJPEG na 8080 | PACOTE (GetLivingVideoUrl); Detetive; Centauri 2: só com câmera instalada | provado na CC2 do dono |
| enviar_e_imprimir | sim | HTTP PUT `/upload` (1 MB, X-File-MD5, X-Token) + 1020 | SDK `elegoo_fdm_cc2_http_transfer.cpp:66`, START_PRINT `:59-98` | provado na CC2 do dono (registros) |
| Canvas (estado / cores) | sim | 2005 (estado), 2003 (dados do filamento), 2004 `{"auto_refill"}` | SDK tabela `:1418-1419`; PACOTE | 2003/2004 não usados |

## 4. Envio e imprimir (tarefa 3)

Caminho [PROVADO no código]: `start_print` / `start_local_print_with_record` → `start_local_print` (`:1037`) →
`upload_http` (`:921`, pedaços de 1 MB na mesma conexão, `:973`; refaz uma vez em 9004/9000, `:1025`) → `request_wait(1020)`
com 20 s (`:1064`); 1026 (falta malha) repete com `bedlevel_force`; sem resposta, registra de novo + PING e repete.
`start_send_gcode_to_sdcard` só envia. `start_sdcard_print` (`:1111`) **agora espera** a resposta (antes publicava e dizia
"pronto").
Mudança: o motivo da recusa do 1020 vai em português (`motivo_da_recusa`), o número só no registro.

Registros de produção (só leitura, sem e-mail/IP/série):
- `slc_diagnostico`: 9004 (MD5 não confere) 4× em 26/11 (beta.146) — corrigido depois com a conexão única; nenhum depois.
  "não respondeu ao pedido de impressão" em 15/11 (beta.59/60) e 02/12 (beta.164, teste de mesa) — o batimento (PING) e o
  novo registro já existem; nenhum depois de 02/12. Buscas na rede sem achar a impressora: 8× (até 20/12) — é a descoberta
  UDP, não o envio.
- `slc_dispositivo_erro` (7): 707 tampa do cabeçote 3×, 704 nivelamento 2×, 1242 e 1263 Canvas — erros da impressora,
  já traduzidos (`texto_do_erro`).

Dúvida [SUPOSIÇÃO]: na Centauri 2 sem timelapse o SDK manda `delay_video=false`; nós mandamos o que o cliente marcou.
Conferir na Centauri 2 real se `delay_video=true` é recusado.

## 5. Laboratório (tarefa 4) — `/root/trabalho/lab-120-elegoo-cc2/`

- `cc2_falsa.py`: broker MQTT mínimo + CC2 falsa, só em 127.0.0.1 (usuário `elegoo`, código `123456`). Luz → sucesso;
  bico → recusa 1009; mesa → nunca responde; ventilador → responde em 2 s; velocidade → responde sem `error_code`;
  pausar → 1010; 1020 com "naoexiste" → 1021.
- `prova_resposta.cpp`: o agente real conversando com a CC2 falsa. `compilar.sh` compila **só** o agente, o cliente MQTT e
  os testes (não o programa). `rodar-prova.sh` roda tudo.
- Testes: `tests/slic3rutils/test_filuna_cc2_resposta.cpp` (6 casos) + `test_elegoo_cc2_estado.cpp` (4 casos, já existia).

Saída da prova (prazo do laboratório 4 s):
```
maior tempo segurando a linha que pediu: 0.169543 ms
  pausar: recusou — A impressora recusou: A impressora não está imprimindo, então este comando não vale agora. [código 1010 só no registro]
  velocidade: incerto — A impressora respondeu, mas não disse se fez. Confira na tela dela.
  ventilador: feito — Feito.
  mesa: sem_resposta — A impressora não respondeu em 4 s. Confira na tela dela.
  bico: recusou — A impressora recusou: A impressora está ocupada agora. Espere ela terminar o que está fazendo e tente de novo. [código 1009 só no registro]
  luz: feito — Feito.
imprimir da impressora (arquivo que não existe): -2 — a impressora recusou iniciar a impressão: A impressora não achou o arquivo para imprimir. Envie de novo.
imprimir da impressora (arquivo que existe): 0
PROVA OK
```

## 6. Pedidos para arquivos compartilhados (não mexi)

1. **`src/slic3r/GUI/FilunaDispositivos.cpp:752`** — a Centauri 2 vai para o agente errado (SDCP):
   ```cpp
   if (id == "elegoo" && modelo.find("Carbon 2") == std::string::npos && modelo.find("CC2") == std::string::npos &&
       modelo.find("Centauri 2") == std::string::npos)
       return "filuna_elegoo_sdcp"; // Centauri Carbon / Neptune 4: SDCP v3
   ```
   ("Elegoo Centauri Carbon 2" não contém "Centauri 2", então a CC1 e a Centauri continuam no SDCP.)
2. **`src/slic3r/GUI/FilunaDispositivos.cpp:2022`** (`controle()`) — dizer à tela que ficou esperando:
   ```cpp
   } else
       r = o->publish_json(json{{"filuna", f}}, 1);
   if (r != 0)
       return {{"erro", "A impressora não aceitou o comando (" + std::to_string(r) + ")."}};
   if (o->printer_agent_id == "filuna_elegoo_cc2")
       return {{"ok", true}, {"esperando", true}};
   return {{"ok", true}};
   ```
   e uma ação nova de leitura (em `FilunaPanel.cpp`, junto de `dispositivos.controle`, `:1577`):
   ```cpp
   if (action == "dispositivos.resultado")   // só lê; não espera
       return FilunaElegooCC2Agent::resultados(dados.value("dev_id", std::string()));
   ```
   (Quando existir a guarda única `Utils/FilunaResultados.hpp` do plano, a CC2 passa a escrever nela; a forma do JSON é a mesma.)
3. **`resources/web/filuna/dispositivo.html:609`** — em vez de "Comando enviado para a impressora.", se `r.esperando`:
   mostrar "Pedido enviado — esperando a impressora…" e chamar `dispositivos.resultado` a cada 1 s (no máximo pelo prazo
   + 2 s) mostrando `motivo` do primeiro item com o mesmo `controle`; parar em `feito`/`recusou`/`incerto`/`sem_resposta`.
4. **`FilunaControles.hpp` / lista `CONTROLES` (`FilunaDispositivos.cpp:118`)** — nada a acrescentar agora. Não pôr
   `extrudar`/`recuar` (não existem) nem `pular_peca`. "Carregar/retirar no cabeçote" (1024/1025) só depois do teste real.
   `camara` só como leitura (`chamber_temper`).

## 7. O que precisa de impressora real (com alguém presente)

1. A CC2 responde `{"error_code": 0}` a cada controle (1026-1031, 2001/2002, 1007, 1021-1023)? Algum responde sem
   `error_code` (vira "incerto")? Quanto tempo leva cada um?
2. Textos reais de recusa: mover sem zerar, temperatura fora do limite, pausar sem imprimir.
3. `ztemperature_sensor` é mesmo a câmara na CC2 (o valor bate com o da tela dela)?
4. Valores de `velocidade` (`mode` 0-3) na CC2.
5. Centauri 2: conecta pelo mesmo caminho (depois do pedido 1)? `delay_video` é recusado? Câmera só com o acessório?
6. Feed/Retreat (1024/1025): o que fazem de fato, se pedem bico quente, se valem com Canvas.

## 8. O que foi e o que NÃO foi testado

- Testado: sintaxe do `FilunaElegooCC2Agent.cpp` (rc=0, comandos da pasta teste-fisico); 10 casos de teste (92 conferências)
  num executável pequeno do laboratório; prova contra a CC2 falsa (PROVA OK).
- Não testado: o programa inteiro (não compilado, por regra); o executável `slic3rutils_tests` do CMake (a linha foi
  acrescentada, mas ele não foi compilado); a tela (não mostra o resultado até os pedidos da seção 6); nenhuma
  impressora real.

## 9. 2.5.122 — "Ocupada" não é "imprimindo" (caso do dono, 22/12/2026)

### O que aconteceu
- A CC2 do dono, cadastrada pelo IP, ficou no acompanhamento em segundo plano (`GUI/FilunaAoVivo.cpp`) enquanto a Kobra
  estava aberta na tela. Parada, com o bico frio, ela apareceu como **"imprimindo" com 0%**.
- Causa, em duas regras antigas que se somam (nenhuma veio da 2.5.120/121):
  1. `FilunaElegooCC2Agent::estado_seguro` (15/12): leitura "INCERTO" (código ocupado 3–13/15 ou sem `machine_status`)
     **fora** de uma impressão vira `PREPARE`, para nunca dizer "livre" sem certeza.
  2. `FilunaAoVivo::estado_de` e `estado_legivel` (cartão) traduzem `PREPARE` como **"imprimindo"**.
- Estrago provado: quando a leitura voltou a "livre", o site disparou **"Impressão concluída"** (eventos 2897 em 20/12 e
  2989 em 22/12) e marcou a Elegoo como **"limpar a mesa"**, que segura a fila da Farm. No programa, a mesma volta
  dispara o aviso de concluída, o som e a **baixa no estoque** (vigia de `FilunaDispositivos.cpp`).
- A conexão da Elegoo depois da atualização automática levou perto de 3 min (primeira foto da câmera às 14:18:47 UTC,
  programa aberto às 14:15:50). Hipótese mais provável, NÃO provada (o registro da hora já tinha saído): cadastrada pelo
  IP, cada agente novo precisa achar o número de série pela rede (`serie_pelo_ip`, 4 s); se a busca falha, o
  acompanhamento espera 60 s, e uma conexão que não avisa é abandonada só em 2 min.

### A regra nova
1. **Estado "ocupada"** (só dentro do programa e da tela): a CC2 avisou um estado ocupado ou incerto **sem impressão em
   andamento** (`gcode_state == "PREPARE"` com `filuna_incerto`). A tela mostra **"Ocupada · conferindo o que ela está
   fazendo"**, sem barra de progresso e sem botões de pausar/cancelar.
2. **No meio de uma impressão nada muda**: o incerto continua "imprimindo" (regra de 15/12), para não fechar o trabalho
   no meio de uma troca de cor ou de um nivelamento.
3. **Avisos e estoque**: "ocupada" não é "imprimindo". Sair de "ocupada" para "livre" **não** dispara aviso de
   concluída, som, evento da casa nem baixa no estoque.
4. **Site**: o programa manda ao site `"estado": "ocupada"`. O site de hoje entende estado desconhecido como "livre"
   (`modulos.py` `_fixar_impressora`), o que acaba com o falso "concluída". A Farm pode então oferecer a impressora como
   livre enquanto ela está ocupada: se mandar imprimir, a própria CC2 recusa ("ocupada", código 1009) e a tela explica.
   Melhoria do site (separada, depois): reconhecer "ocupada" e não mandar peça para ela.
5. **Conexão mais rápida**: o número de série achado por qualquer agente da CC2 fica guardado no programa (IP → série),
   e o agente seguinte (o acompanhamento, ou a reconexão) usa o guardado em vez de procurar de novo pela rede. A
   primeira falha do acompanhamento tenta de novo em 15 s (as seguintes continuam em 60 s).
6. **Estado pedido de novo**: enquanto a CC2 não mandou a situação da máquina (`machine_status`), o agente pede o estado
   (método 1002, só leitura) de novo, no máximo a cada 10 s. Os empurrões da CC2 trazem só o que mudou: se a resposta do
   começo se perde, a situação não chegava até a impressora mudar (os 8 min de "imprimindo" do caso do dono).
7. **Quem trata "ocupada" como ocupada** (revisão independente, 22/12): a tomada inteligente que espera o bico esfriar
   não desliga (`FilunaCasaAvisos.cpp`); o Raio X não roda teste (`FilunaDiagnostico.cpp`); Pausar/Cancelar ficam
   desligados; a câmera IA não vigia (só "imprimindo"). O cartão da impressora ativa lê "ocupada" do próprio
   `print_status == "PREPARE"` da CC2 (na CC2 o PREPARE só sai do caso incerto fora da impressão), sem marca global.
8. **Série guardada vale 10 min** e é esquecida quando a conexão falha ou cai (o IP pode ter passado a outra impressora).
   A nova tentativa em 15 s vale só enquanto a impressora não conectou nenhuma vez nesta execução do programa.
9. **Janela aceita**: logo depois de conectar, antes da 1ª situação da máquina, a CC2 aparece "ocupada" por até ~10 s,
   inclusive se estiver imprimindo (reabrir o programa no meio de uma impressão). O site lê "ocupada" como livre, mas
   só avisa fim de impressão depois de 5 min parada (`FIM_CONFIRMA_S` em `modulos.py`); o programa não avisa nada.
10. **Registro**: a CC2 escreve no registro, uma vez por mudança, o código de situação que levou ao "ocupada" (sem IP nem
   série), e o acompanhamento escreve em quantos segundos cada impressora conectou. Assim o próximo caso se prova.

### Arquivos
- `src/slic3r/Utils/FilunaElegooCC2Agent.{hpp,cpp}`: série guardada por IP (estática, com trava); registro do código.
- `src/slic3r/Utils/FilunaTelaRegras.hpp`: `estado_do_relatorio(gcode_state, incerto)` — a tradução num lugar só, com teste.
- `src/slic3r/GUI/FilunaAoVivo.cpp`: usa a tradução; nova tentativa em 15 s na 1ª falha; tempo de conexão no registro.
- `src/slic3r/GUI/FilunaDispositivos.cpp`: cartão da impressora ativa mostra "ocupada" (CC2); vigia ignora "ocupada".
- `src/slic3r/GUI/FilunaCasaAvisos.cpp`, `src/slic3r/GUI/FilunaDiagnostico.cpp`: "ocupada" não desliga tomada nem testa.
- `resources/web/filuna/dispositivo.html`, `meu-espaco.html`, `raiox.js`: rótulo "Ocupada".
- Testes: `tests/slic3rutils/test_elegoo_cc2_estado.cpp` (casos novos).

### Como conferir com a impressora (com alguém presente, sem mexer nela)
- Abrir a Kobra na tela e deixar a CC2 parada em segundo plano: o cartão da CC2 mostra "Livre" ou "Ocupada", nunca
  "Imprimindo · 0%"; nenhum aviso de "concluída" chega.
- Fechar e abrir o programa: anotar em quanto tempo a CC2 aparece ligada (o registro diz "conectada em N s").
