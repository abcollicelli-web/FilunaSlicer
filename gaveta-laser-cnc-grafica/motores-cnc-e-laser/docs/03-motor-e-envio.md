# Como o motor de laser e CNC funciona

O **Filuna CAM** é um programa próprio da Filuna 3D, sem tela, que o Filuna Slicer vai chamar, do
mesmo jeito que hoje ele chama os fatiadores oficiais de cada fabricante. O código está em
[`../codigo`](../codigo) e o manual de uso completo (todos os comandos) em
[`../codigo/README.md`](../codigo/README.md).

Ele ainda **não está ligado** à interface nem à compilação principal do fatiador. Isso só acontece
depois que o Anderson aprovar as telas.

## O caminho de um trabalho

```
desenho (SVG) ou foto (PNG)
   + trabalho (JSON: máquina, camadas por cor, material)
   + perfis (máquina, material, ferramenta)
        │
        ▼
  filuna-cam gerar ──► G-code + prévia SVG com a marca Filuna + relatório JSON (avisos, tempo)
        │
        ▼
  filuna-cam enviar ──► máquina (cabo USB ou Wi-Fi) ou máquina virtual
        │                 lê a máquina antes ($I, $$), confere, manda linha por linha,
        │                 pausa, continua, para, avisa erro com a linha e o motivo
        ▼
  relatório do envio + desenho do que a máquina fez
```

## As partes do código

| Arquivo | O que faz |
|---|---|
| `src/svg_import.*`, `src/image.*` | lê o desenho (cada cor vira uma camada) e a foto |
| `src/shapes.*`, `src/toolpath.hpp` | desloca contornos (kerf, fresa), abas, ordem de corte (furos antes do contorno) |
| `src/planner.*` | transforma camadas em operações: linha, preenchimento, imagem, perfil, bolsão, furo |
| `src/profiles.*` | lê e valida perfis com herança (`"herda"`) |
| `src/gcode.*` | escreve o G-code para GRBL, grblHAL, FluidNC e Marlin |
| `src/material_test.*` | grade de teste de material (potência × velocidade) |
| `src/preview.*` | prévia SVG com a marca Filuna |
| `src/conexao.*` | cabo USB (porta serial) e Wi-Fi (TCP) no Linux, macOS e Windows |
| `src/envio.*` | conversa com a placa: confere, conta as letras na memória dela, pausa, para |
| `src/maquina_virtual.*` | máquina de mentira que responde como a placa de verdade e desenha o que fez |
| `src/main.cpp` | os comandos `gerar`, `enviar`, `emulador`, `teste-material`, `listar`, `validar-perfis` |

## Perfis em três partes

- **Máquina** (`codigo/profiles/maquinas`): tamanho da mesa, firmware, tipo e potência do laser,
  rotação, avanço e aceleração. Um perfil pode herdar de outro; os que começam com `_` são só base.
- **Material** (`codigo/profiles/materiais`): energia por milímetro para cada tipo de laser, carga de
  cavaco para a CNC. O PVC fica **proibido** no laser (solta cloro).
- **Ferramenta** (`codigo/profiles/ferramentas`): fresas e brocas.

Usar **energia por área** no lugar de "potência e velocidade" é o que deixa o mesmo ajuste servir em
outro laser. É a lacuna que a pesquisa achou nos outros programas.

Os valores dos materiais são **pontos de partida**, não foram medidos numa máquina. Antes de um
trabalho grande, a pessoa faz a grade de teste.

## Envio para a máquina

- **Cabo USB:** porta serial, 115200 por padrão (o que quase todas usam).
- **Wi-Fi:** conexão direta na porta 23 (a mais comum nas placas ESP32).
- **Firmwares:** GRBL 1.1, grblHAL, FluidNC e Marlin.
- **Memória da placa:** o Filuna conta as letras que já mandou e não passa de 128 no GRBL (1024 no
  grblHAL). Assim a máquina nunca fica sem comando e nunca recebe demais.
- **Antes da primeira linha:** para se o modo laser (`$32`) não bate, se a máquina está travada, se o
  trabalho não cabe na mesa ou se uma linha é longa demais. Ajusta a potência sozinho quando o
  máximo da máquina (`$30`) é outro.
- **Ensaio:** com `--ensaio` a placa só confere o arquivo (`$C`): nada mexe, nada queima.
- **Durante:** pausar, continuar e parar. Erro e alarme param tudo e dizem a linha e o motivo.
- **Marcas fechadas** (xTool F1 e M1, K40 de fábrica, Snapmaker 2.0 e Artisan, Carvera): por
  enquanto só salvar o arquivo e avisar com clareza.

## Máquina virtual

Responde como uma placa de verdade: boas-vindas, estado, ajustes (`$$`), memória de 128 letras,
erros e alarmes com o mesmo número, modo laser, fins de curso e pausa. No Marlin ela também confere
o número da linha e pede de novo quando chega errado. Ela desenha o que "fez" e avisa o que a
máquina real não avisa (fresa entrando com o motor parado, laser ligado com a máquina parada).

Ela pode virar uma porta serial de mentira (`--pty`) ou um Wi-Fi local (`--tcp`), para testar o
envio de ponta a ponta sem máquina nenhuma.

## Exemplos que vêm junto

| Exemplo | Máquina | Prévia |
|---|---|---|
| Chaveiro Filuna (corte e marcação) | laser | [`chaveiro-laser.png`](../imagens/previas/chaveiro-laser.png) |
| Foto gravada | laser | [`foto-laser.png`](../imagens/previas/foto-laser.png) |
| Grade de teste de material | laser | [`grade.png`](../imagens/previas/grade.png) |
| Porta-copo (bolsão, furos e contorno com abas) | CNC | [`porta-copo-cnc.png`](../imagens/previas/porta-copo-cnc.png) |

![Chaveiro no laser](../imagens/previas/chaveiro-laser.png)
![Porta-copo na CNC](../imagens/previas/porta-copo-cnc.png)
