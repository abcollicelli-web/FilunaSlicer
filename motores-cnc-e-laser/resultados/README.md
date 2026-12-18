# Resultados dos testes simulados (18/12/2026)

| Arquivo | O que é | Envios | Falhas |
|---|---|---|---|
| `maquina-virtual-filuna.json` | 16 máquinas na máquina virtual do Filuna, rodada feita depois de mudar o código para esta pasta | 51 | 0 |
| `firmware-oficial-grbl-1.1h.json` | 12 máquinas no GRBL 1.1h oficial (grbl-sim), rodado no servidor da Filuna; é um resumo da saída do servidor, porque a pasta de lá foi apagada como combinado | 38 | 0 |
| `firmware-oficial-grblhal-ortur.json` | Ortur Laser Master 3 no grblHAL oficial (cabo e Wi-Fi) | 4 | 0 |
| `firmware-oficial-grblhal-cnc3018.json` | CNC 3018 no grblHAL oficial | 3 | 0 |

As tabelas legíveis estão em [`../docs/04b-resultados-por-maquina.md`](../docs/04b-resultados-por-maquina.md)
e o método em [`../docs/04-testes-simulados.md`](../docs/04-testes-simulados.md).

Campos principais: `codigo` (`ok`, `parado`, `sem_ensaio`), `linhas` / `total_linhas`,
`feito_mm` ou `queimado_mm` (comprimento feito; `null` = não medido), `passou`.
