# Pular peça — leia primeiro

Pasta para a sessão que vai construir. Tudo aqui é estudo, regras e simulador. **Nenhuma linha do programa foi mudada.**

| Arquivo | O que é |
|---|---|
| `LEIA-PRIMEIRO.md` | Este guia: desenho do projeto, ordem de construção, como repetir os testes |
| `PROJETO.md` | Estudo completo, 25 regras (R1 a R25), fontes, testes físicos que faltam |
| `simulador/fatiar_mesa.py` | Fatia uma mesa de N peças na Elegoo CC2 com o Orca do servidor |
| `simulador/sim.py` | Impressora simulada, gerador "continuar sem a peça", conferência de camadas, impressora falsa (regras de calibrar) |
| `simulador/rodar.py` | Teste das 4 formas de saber onde parou + teste da impressora falsa |
| `simulador/estrategia_e.py` | Teste do "parar em cima da peça ruim" |

Base de código: ramo `filuna/update-2.5.109` (compilação aprovada no commit `3b55e711`, 16/12/2026).

## Desenho do projeto

```mermaid
flowchart TD
  A[Cliente toca em pular peça] --> B[Tela única com a mesa<br/>peças numeradas, confirma]
  B --> C{A impressora tem<br/>o comando?}
  C -- Sim: Bambu, Klipper, Anycubic --> D[Filuna manda o comando<br/>a impressora faz o resto]
  C -- Não: Elegoo e outras --> E[Parar em cima da peça ruim<br/>continua com arquivo novo]
  D --> F[Confere e mostra pulada<br/>as outras continuam]
  E --> F
```

Sistema para as impressoras sem o comando:

```mermaid
flowchart TD
  A[Segue a posição do bico<br/>lê 1 vez por segundo] --> B[Bico entra na peça ruim<br/>Filuna manda pausar]
  B --> C{Parou em cima dela?}
  C -- Não --> T[Continua a impressão<br/>tenta na próxima camada<br/>máximo 5 vezes]
  T --> A
  C -- Sim: camadas fechadas --> D[Recorta o arquivo original<br/>tira só a peça ruim]
  D --> G[Trava de segurança<br/>nenhum comando de calibrar]
  G --> H[Envia e continua<br/>bico sobe antes de andar]
```

## Quem faz o quê

| Marca | Situação | Dono |
|---|---|---|
| Klipper (Snapmaker U1, Creality K, Qidi) | Feito no 2.5.109 (`FilunaImpressao.cpp`, "Farm fácil") | outra sessão |
| Bambu | Sinal pronto; envio no update | outra sessão |
| Anycubic | Tem comando; texto exato ainda não achado | este projeto |
| Elegoo CC2 | Sem comando; recebe posição do bico (`gcode_move`) | este projeto |
| Elegoo CC1 (SDCP) | Sem comando; só começar/pausar/continuar/parar | este projeto |
| Flashforge, PrusaLink | Não estudados | este projeto |

## Ordem de construção (caminho sem comando)

1. **Teste de mesa vazia na Elegoo, com alguém presente** (PROJETO.md, seção 6). Sem ele aprovado, parar aqui.
2. Portar `gerar()` de `simulador/sim.py` para C++ (módulo novo, sem tela). Mesmo resultado, byte a byte, nos arquivos de teste.
3. Portar a trava `PERIGO` + regra "primeiro sobe, depois anda" (função `impressora_falsa`). O envio é recusado se a trava falhar.
4. No agente da impressora: ler a posição do bico pelo menos 1 vez por segundo durante a impressão.
5. Lógica "parar em cima da peça ruim" (`estrategia_e.py`): pausar ao entrar no contorno da peça; conferir pela posição; se passou, continuar e tentar de novo (até 5).
6. Parar o trabalho antigo, enviar o arquivo novo, iniciar. Mesa aquecida o tempo todo.
7. Ligar o botão só para o modelo que passou no teste físico (R6).

## Critérios de aceite (os mesmos da simulação)

- Cada peça boa recebe cada camada **uma vez só** (função `conferir`: tolerância de 2%).
- Nada é impresso na peça pulada depois da parada.
- Arquivo novo sem G28, G29, BED_MESH_CALIBRATE, PROBE, Z_TILT, QUAD_GANTRY, G32, limpeza de bico.
- Primeiro movimento do arquivo novo é subir o bico.
- Gerar o arquivo em menos de 1 s (simulado: 0,04 s).

## Como repetir os testes (servidor)

    cd /root/trabalho/pular-peca
    /opt/filuna-testvenv/bin/python fatiar_mesa.py 6 20        # mesa6.gcode  (peças de 18 mm)
    /opt/filuna-testvenv/bin/python fatiar_mesa.py 6 20 2.5    # mesa6g.gcode (peças de 45 mm)
    /opt/filuna-testvenv/bin/python rodar.py mesa6.gcode 200
    /opt/filuna-testvenv/bin/python estrategia_e.py mesa6.gcode 60
    /opt/filuna-testvenv/bin/python estrategia_e.py mesa6g.gcode 60

`rodar.py` com 200 paradas leva alguns minutos; rodar em segundo plano (`setsid nohup`).

Resultados de 16/12/2026:
- Linha exata: 200/200 perfeitas. Só a camada: no máximo 16/200.
- Parar em cima da peça ruim, leitura a cada 1 s: 54/60 (peças de 18 mm) e 60/60 (peças de 45 mm).
- Impressora falsa: arquivo original religado bate 200/200; arquivo novo passa 200/200 se a impressora lembra a posição e trava 200/200 se esqueceu.

## O que NÃO foi testado

- Nada em impressora física.
- Nada rodando dentro do Filuna Slicer.
- Atrasos de leitura e de pausa são suposições (0,3 a 3 s).
- Temperatura (bico, mesa, peça) não é simulada.
- Multicor e torre de purga não foram simulados.
