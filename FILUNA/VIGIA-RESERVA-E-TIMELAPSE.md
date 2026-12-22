# 2.5.121 — Vigia com cabeça de reserva no programa e opção "Gravar timelapse"

Ramo `filuna/2.5.121-vigia-timelapse` (a partir de `8b21f08499`). Duas correções independentes.

---

## 1. Vigia (IA da câmera): cabeça assinada de reserva dentro do programa

### O defeito
A vigia precisa de duas partes: o modelo base (MobileNetV2, `resources/web/filuna/ia/mobilenetv2-caracteristicas.onnx`,
já vem no programa) e a "cabeça" treinada pela Filuna (o que separa *ok*, *espaguete* e *peça solta*). A cabeça só
chegava baixando de `GET /api/slicer/v1/camera-ia/modelo`. Sem internet, sem conta, com o servidor fora ou com a chave
ainda sem resposta, a vigia ficava parada com "o modelo ainda não chegou".

### Por que acontecia (não era decisão de propósito)
O código da 2.5.107 (`FilunaCameraIA.cpp`) **já procurava** uma cópia no programa:
`resources/web/filuna/ia/modelo.assinado.json` (função `arquivo_embutido()`, origem "programa"). Só que a cabeça foi
treinada e publicada depois (15/12/2026, versão 1.0.0, canal "todos"), e o arquivo nunca foi colocado no pacote. O
caminho de reserva existia, mas estava vazio.

### O que muda
- Novo arquivo `resources/web/filuna/ia/modelo.assinado.json`: a cabeça 1.0.0 do canal "todos", **exatamente** como o
  servidor entrega (`{"documento": <texto exato>, "assinatura": <Ed25519 base64>}`). A assinatura é a da Filuna e o
  programa confere com a chave pública fixa (a mesma das correções de perfis). O `base_sha256` dentro dela bate com o
  `mobilenetv2-caracteristicas.onnx` que vai no programa.
- A regra de escolha saiu do `FilunaCameraIA.cpp` para `src/slic3r/Filuna/FilunaCameraIAModelo.{hpp,cpp}` (sem tela,
  para ter teste). A regra é a mesma de antes:
  1. Lê a cópia do programa e a do servidor (`<data_dir>/filuna/camera-ia/modelo.assinado.json`).
  2. Cada uma só vale se a assinatura Ed25519 bater **e** o documento for uma cabeça válida (tipo `camera_ia_modelo`,
     versão semver, `classes[0] == "ok"`, pesos/viés/média/desvio do tamanho certo).
  3. Usa a do servidor se for válida e de versão **maior**; senão a do programa; se nenhuma valer, nada (vigia parada).
  4. Cabeça sem assinatura válida **nunca** é aceita, nem a do programa (se alguém trocar o arquivo, ela é ignorada).
- Nada mais muda: a chave `camera_ia`/`camera_ia_beta` continua mandando se a vigia aparece, o aceite do beta
  continua, a pausa automática continua desligada por padrão e atrás da chave `camera_ia_pausa`.

### Regra de uso
- **Atualizar a cabeça para todos**: publique no servidor (lab/camera_ia/publicar_modelo.py, versão maior). Os
  programas baixam sozinhos e preferem a nova. Não precisa de versão nova do programa.
- **Atualizar a reserva do programa** (opcional, numa versão nova do fatiador): rode
  `python3 lab/camera_ia/embutir_modelo.py` no servidor. Ele copia o `todos.json` + `todos.json.sig` publicados, confere a
  assinatura e o `base_sha256` contra o ONNX do programa e grava `resources/web/filuna/ia/modelo.assinado.json`. Nunca
  edite esse arquivo à mão: qualquer byte mudado invalida a assinatura e a reserva deixa de valer.
- A reserva só é usada com a vigia liberada (chave) e ligada pelo cliente; ela não liga nada sozinha.

### Caminhos de uso
- `FilunaCameraIA::modelo()` → `CameraIAModelo::escolher(texto_programa, texto_servidor)` → cabeça com `origem`
  "programa" ou "servidor".
- `FilunaCameraIA::atualizar()` → baixa do servidor → `CameraIAModelo::conferir()` + `mais_novo()` → grava a cópia do
  servidor só se for válida e mais nova.
- Tela: `ia.estado` mostra `modelo.versao` e `modelo.origem`; `ia.modelo` entrega a cabeça para `ia/vigia.html`.

### Como conferir na mão
- Programa sem internet, conta com a chave da vigia: a aba Dispositivo mostra a vigia pronta, com "origem programa".
- Teste Catch2: `tests/slic3rutils/test_filuna_vigia_timelapse.cpp` (marcas `[FilunaVigia]` e `[FilunaTimelapse]`).
  Sem compilar o programa inteiro: `/root/trabalho/lab-121-vigia-timelapse/compilar.sh` e depois `build/teste_vt`.
  O caso Bambu (`timelapse` no `project_file`) está em `test_filuna_bambu_lan.cpp`.

---

## 2. Opção "Gravar timelapse" no envio

### O defeito
No envio pelo Filuna (`FilunaImpressao::imprimir`, telas do Filuna para os agentes `filuna_*`), o pedido à impressora
ia sempre com `task_record_timelapse = false`. Mesmo as impressoras que gravam timelapse nunca gravavam.

### O que muda
- A tela "Conferir antes de imprimir" (`JanelaConfirmar`, `FilunaEnvio.cpp`) ganha a caixa **"Gravar timelapse"**, na
  linha da mesa, ao lado de "Nivelar a mesa antes".
- A caixa só aparece nas marcas cujo agente do Filuna já sabe mandar o pedido de timelapse
  (`Filuna::Envio::agente_grava_timelapse`):
  - `filuna_bambu_lan` (Bambu Lab, campo `timelapse` do `project_file`)
  - `filuna_anycubic_lan` (Anycubic, `timelapse.status`)
  - `filuna_elegoo_cc2` (Elegoo Centauri Carbon 2, `delay_video`)
  - `filuna_elegoo_sdcp` (Elegoo SDCP, `Tlp_Switch`)
  - `filuna_flashforge_lan` (Flashforge, `timeLapseVideo`)
  Prusa (`filuna_prusalink`) e as outras não mostram a caixa e continuam mandando `false`.
- **Vem desmarcada.** O Filuna só manda `true` quando o cliente marca. A escolha fica guardada neste PC em
  `app_config` `filuna_imprimir_timelapse` ("1"/"0"); sem nada guardado, é desmarcada.
- Quem não marca continua exatamente como antes (`false`).
- A Farm (envio automático, `farm_imprimir_mesa`) continua mandando `false`: não há tela para o cliente marcar.

### Regra de uso
- Impressora sem câmera ignora o pedido (nada de errado acontece, só não sai vídeo).
- Timelapse ocupa espaço no cartão/memória da impressora. Por isso vem desligado e só liga quando o cliente marca.
- Para mostrar a opção numa marca nova: o agente precisa mandar `task_record_timelapse` no pedido de impressão; depois,
  acrescente o id do agente em `agente_grava_timelapse` e um caso no teste.

### Caminhos de uso
- `FilunaImpressao::imprimir()` → `JanelaConfirmar(..., mostrar_timelapse = agente_grava_timelapse(agente))` →
  `confirmar.timelapse()` → `Envio::pedir_timelapse(agente, marcado)` → `PrintParams::task_record_timelapse` →
  agente da marca.

### Não testado com impressora real
Nenhum pedido foi mandado a impressora real. A ida do campo até o JSON da Bambu é coberta por teste; nas outras marcas
o campo já era lido pelos agentes (código anterior, sem mudança).
