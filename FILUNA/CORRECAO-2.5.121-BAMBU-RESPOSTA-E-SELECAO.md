# Correção 2.5.121 — Bambu mostra a resposta real e a impressora ativa não se perde quando cai

Ramo: `filuna/2.5.121-bambu-selecao` (a partir de `8b21f08499`, ramo `filuna/2.5.120-motor-orca`).
Plano de origem: `FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md` (seção 2.2 e etapa E3) e `FILUNA/MARCAS/bambu.md` (seção 5).

## Defeito 6 — Bambu: a tela só dizia "Comando enviado" (pendência E3)

### O que estava errado

O agente da Bambu LAN (`Utils/FilunaBambuLanAgent.cpp`) já reconhecia a resposta da impressora a cada comando
(`ler_resposta`, `resposta_de`, 64 respostas guardadas por `sequence_id`). Mas `controle_honesto()` em
`GUI/FilunaDispositivos.cpp`, no caminho "padrão" (Bambu), mandava o comando pelo `MachineObject` e devolvia só
`{"ok": true}`. A tela mostrava "Comando enviado" mesmo quando a impressora recusava (por exemplo, Modo
Desenvolvedor desligado).

### O que mudou

- `controle_honesto()` lê `MachineObject::m_sequence_id` antes e depois do `command_*`. Os números usados nesse
  intervalo são os `sequence_id` das mensagens que saíram. Com o agente `filuna_bambu_lan`, vira um pedido da tela
  (`novo_pedido` + `responder`), igual aos outros agentes (via `"bambu"`).
- `ler_resultado()` (via `"bambu"`) pergunta ao agente `resposta_de(seq)` para cada número e usa a regra pura
  `Tela::resultado_bambu` (`Utils/FilunaTelaRegras.hpp`):
  - uma mensagem aceita (`result: success`) basta: **feito** (temperatura, luz, ventilador, velocidade) ou
    **enviado** (home, mover, carregar, descarregar: a impressora aceitou e continua mexendo);
  - todas responderam e nenhuma foi aceita: **recusou**, com a frase do agente (`RespostaComando::texto()`, sem
    número de código; Modo Desenvolvedor desligado tem frase própria);
  - ainda faltam respostas: **esperando**; passado o prazo (12 s; 22 s para carregar/descarregar): **sem resposta**;
  - o agente sumiu (trocou de impressora ou de marca): **sem conexão**.
- A luz da Bambu sai em duas mensagens (`chamber_light` e `chamber_light2`); a impressora com uma luz só pode recusar
  ou não responder a segunda. Por isso "uma aceita basta".
- Continua como antes ("Comando enviado"): o plug-in fechado `bbl`, comando que não publicou nada com número, e
  comando que soltou mais de 4 mensagens.
- Nenhuma mudança no que vai à impressora: os mesmos comandos de antes, só a leitura da resposta é nova.
- `FilunaBambuLanAgent::set_erro_so_no_filuna` continua desligado (a janela de erro do Orca segue igual).

### Regra de uso

- A tela já trata `{"pedido", "esperando", "prazo_s"}` e consulta `dispositivos.resultado` (mesmo caminho do
  Klipper, CC2, Flashforge e Creality). Nada muda no `dispositivo.html`.
- Só com a chave `motor_unico` (como todo o `controle_honesto`). Sem a chave, nada muda.

## Defeito 8 — a impressora ativa que cai perdia a seleção ("Abra o cartão…")

### O que estava errado

Quando a conexão da impressora aberta caía ou falhava, o programa tirava a seleção
(`GUI/GUI_App.cpp`, ramos `ConnectStatusFailed` e `ConnectStatusLost`) e, com isso, também apagava a "última
impressora" do Orca (`record_user_last_machine("")` dentro de `set_selected_machine("")`). O Filuna não guardava qual
era a impressora do cartão. Todo `controle()`/`comando()` seguinte respondia "Abra o cartão da impressora antes de
comandar." (9 dos 14 avisos), e ninguém ligava a impressora de novo quando ela voltava.

### O que mudou

- `Utils/FilunaTelaRegras.hpp`: classe pura `Tela::SelecaoLembrada` (testada):
  `escolhida`, `viu_selecionada`, `removida`, `caiu`, `religar_agora` (no máximo uma tentativa a cada 30 s).
- `GUI/FilunaDispositivos.cpp`:
  - `selecionar()` e `conectar()` lembram a impressora escolhida; `estado()` lembra a que o programa tem selecionada
    (inclusive escolhida pelas telas do Orca). Seleção vazia **não** apaga a lembrada (é a queda).
  - `estado()` (chamado pelo vigia a cada 10 s e pela tela): com a lembrada caída, o acompanhamento em segundo plano
    (`FilunaAoVivo`, que já tenta a cada minuto, sem janela) passa a olhar por ela; quando a vê **ligada**,
    `religar_lembrada()` seleciona de novo (sem trocar marca nem perfil da Preparação).
  - O cartão da lembrada caída ganha `"religando": true` (a tela pode usar; hoje ignora).
  - `controle()` e `comando()`: sem seleção e a impressora pedida é a lembrada, a resposta passa a ser honesta, com
    `"sem_conexao": true`: "A impressora não está conectada agora… o Filuna liga de novo sozinho quando ela voltar"
    ou "A impressora voltou e o Filuna está ligando de novo…". Outra impressora: continua "Abra o cartão…".
  - Só `excluir()` (cliente removeu) e `esquecer()` (suporte) apagam a lembrada.
- `GUI/GUI_App.cpp`: na queda (`Lost`) e na falha (`Failed`, menos código errado `"5"`) a seleção continua sendo
  tirada como no Orca (desliga a conexão velha), mas a "última impressora" do Orca é guardada de novo, como já se faz
  na troca de marca (`GUI_App.cpp`, troca do agente). Assim o Orca também a liga na próxima abertura.

### Quando NÃO religa

- O cliente trocou para outra marca enquanto ela estava fora (o agente atual é outro).
- Bambu sem código de acesso (o cliente saiu dela pelo Orca, "Log out").
- Código errado (`msg "5"`): o Orca apaga o código e o cliente precisa digitar de novo.
- Impressora excluída ou esquecida.
- Plug-in fechado `bbl` não é acompanhado pelo `FilunaAoVivo`, então não religa sozinho (como antes).

## Caminhos de uso

| Quem chama | O que acontece agora |
|---|---|
| Tela Dispositivos, botão de controle da Bambu (bico, mesa, luz, ventilador, velocidade, home, mover, carregar) | `dispositivos.controle` → pedido → `dispositivos.resultado` mostra feito / enviado / recusou / sem resposta |
| IA do Filuna / site pedindo controle à impressora aberta que caiu | erro honesto "não está conectada… volta sozinha" em vez de "Abra o cartão" |
| Vigia de 10 s (`monitor_iniciar`) | `estado()` religa a impressora lembrada quando o acompanhamento a vê ligada |
| Excluir impressora / suporte esquecer | apaga a lembrada; ela não volta sozinha |

## Testes

`tests/slic3rutils/test_filuna_tela.cpp`, `[FilunaTela]`:
- "Bambu mostra a resposta real do comando" (`resultado_bambu`, `bambu_confirma_fim`).
- "Impressora ativa que cai continua lembrada e volta sozinha" (`SelecaoLembrada`, `texto_sem_selecao`).

Não testado com impressora real (regra do dono: nada de comando em impressora real pelo agente). O formato da
resposta vem do OpenBambuAPI (`mqtt.md`) e dos testes do agente que já existem
(`tests/slic3rutils/test_filuna_bambu_comandos.cpp`).
