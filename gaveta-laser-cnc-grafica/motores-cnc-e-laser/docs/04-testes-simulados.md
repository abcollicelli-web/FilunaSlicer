# Testes simulados, do começo ao fim

O pedido foi: ver como cada máquina recebe o trabalho, rodar tudo simulado no servidor da Filuna e
conferir que a gravação e o corte vão do começo ao fim sem erro, como se fosse uma máquina de verdade.
**Nenhuma máquina física foi ligada.**

Tabelas completas, máquina por máquina: [04b-resultados-por-maquina.md](04b-resultados-por-maquina.md).
Arquivos com os números: [`../resultados`](../resultados).

## Resultado

| Onde rodou | Máquinas | Envios | Falhas |
|---|---|---|---|
| Máquina virtual do Filuna (todas as máquinas com perfil) | 16 | 51 | 0 |
| Firmware oficial **GRBL 1.1h** (grbl-sim), no servidor da Filuna | 12 | 38 | 0 |
| Firmware oficial **grblHAL** (grblHAL Simulator): Ortur Laser Master 3 | 1 | 4 | 0 |
| Firmware oficial **grblHAL** (grblHAL Simulator): CNC 3018 | 1 | 3 | 0 |

No GRBL 1.1h oficial, o comprimento que o laser queimou (somado nos passos do motor) bateu com o
plano do Filuna em todos os lasers, com diferença de no máximo 0,4% (o plano do laser CO₂ é 4.663,6 mm; o dos outros, 4.951,1 mm).

## Como cada máquina foi testada

Para cada máquina do catálogo com perfil, o Filuna gera o mesmo trabalho (chaveiro no laser,
porta-copo na CNC) e manda de três jeitos:

1. **Ensaio:** a placa só confere o arquivo (`$C`). Nada mexe nem queima. O certo é aceitar todas as
   linhas e terminar com 0 mm feito.
2. **Trabalho inteiro:** manda tudo e confere que a máquina terminou parada, sem erro, sem alarme e
   com o comprimento feito igual ao plano.
3. **Parar no meio:** manda e para no meio. O certo é a máquina parar na hora e ficar segura.

As máquinas com Wi-Fi também mandam o trabalho inteiro pelo Wi-Fi simulado.

## Os dois tipos de simulação

**1. Máquina virtual do Filuna** (`codigo/tests/maquinas_simuladas.py`). Feita pela Filuna. Responde
como a placa de cada máquina (GRBL, grblHAL, FluidNC e Marlin), com a memória do tamanho certo.

**2. Firmware oficial, compilado para o computador** (`codigo/tests/simulador_oficial.py`). É o
código de verdade que roda dentro das placas, baixado do GitHub e compilado à parte:

- [grbl-sim](https://github.com/grbl/grbl-sim) (versão 9bdd165) com o [GRBL 1.1h](https://github.com/gnea/grbl) (versão bfb67f0);
- [grblHAL Simulator](https://github.com/grblHAL/Simulator).

O Filuna fala com esse firmware exatamente como falaria pelo cabo. Por isso este é o teste que mais
se parece com uma máquina real.

Para rodar tudo de uma vez: `codigo/tests/rodar_testes_simulados.sh` (como usar está em
[`../codigo/README.md`](../codigo/README.md)).

## Cuidados que apareceram nos testes

- **GRBL oficial preso a um núcleo.** O grbl-sim roda a placa em duas linhas de execução. Em núcleos
  diferentes ele travava no meio. A placa de verdade tem um processador só, então o teste prende o
  simulador a um núcleo (`taskset`).
- **grblHAL solto.** Com o grblHAL foi o contrário: preso a um núcleo ele travava na linha 885. Solto,
  passou. O teste escolhe sozinho (`FILUNA_FIXAR`).
- **Velocidade no simulador.** O Falcon2 pede 67 mil passos por segundo, e o simulador do GRBL não
  passa de uns 30 mil. Só no teste a velocidade fica limitada a 20 mil passos por segundo. Isso fica
  anotado no resultado (`velocidade_limitada`). Na máquina real não muda nada.
- **grblHAL não mede o laser.** O simulador do grblHAL não grava a potência do laser nos passos. Lá o
  comprimento queimado aparece como "não medido". O ensaio, o trabalho inteiro e o parar foram
  conferidos.
- **Marlin não tem ensaio.** A placa Marlin não tem modo de só conferir. O ensaio dá `sem_ensaio` e
  não conta como falha.
- **Outros firmwares ficam fora da rodada do GRBL.** grblHAL, FluidNC e Marlin não rodam no
  simulador do GRBL, por isso aparecem como "não se aplica" nessa tabela.

## Achados úteis

- O Two Trees TTS-20 Pro fica mais lento (202 s contra 158 s) porque a memória de 128 letras não
  acompanha 30.000 mm/min em linhas curtas. É assim na máquina real também.
- O Marlin é bem mais lento, porque recebe uma linha por vez.
- Erro achado e corrigido no caminho: com `--controle`, o programa não fechava no fim.

## No servidor da Filuna

Com o "sim" do Anderson às 10:30, a rodada completa rodou no servidor da Filuna numa pasta isolada
(`/root/trabalho/filuna-cam-simulado`), sem instalar nada no sistema. No fim a pasta (137 MB) foi
**apagada**, como combinado. O resumo daquela rodada está em
[`../resultados/firmware-oficial-grbl-1.1h.json`](../resultados/firmware-oficial-grbl-1.1h.json).

## Depois de mudar a pasta de lugar

Quando o código foi para `motores-cnc-e-laser/codigo`, ele foi compilado de novo do zero e testado
outra vez: 4 de 4 testes (`ctest`) e a rodada da máquina virtual completa, 16 máquinas, 51 envios,
0 falhas. É essa rodada que está em `resultados/maquina-virtual-filuna.json`.
