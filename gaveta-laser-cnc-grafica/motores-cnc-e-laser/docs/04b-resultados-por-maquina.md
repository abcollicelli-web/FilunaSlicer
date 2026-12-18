# Resultados dos testes simulados, máquina por máquina

Gerado a partir dos arquivos em [`../resultados`](../resultados). Explicação do método em [04-testes-simulados.md](04-testes-simulados.md).

"Feito" é o comprimento que o laser queimou (ou que a fresa andou cortando, na máquina virtual). No ensaio a placa só confere, então o certo é 0.

## Máquina virtual do Filuna (todas as 16 máquinas)

**51 envios, 0 falha(s).**

| Máquina | Tipo | Firmware | Caminho | Teste | Resultado | Linhas | Feito |
|---|---|---|---|---|---|---|---|
| Atomstack A24 Ultra 20 W (400 x 365 mm) | laser | grbl | cabo | ensaio (só confere) | ✅ ok | 3179/3179 | 0,0 mm |
| Atomstack A24 Ultra 20 W (400 x 365 mm) | laser | grbl | cabo | trabalho inteiro | ✅ ok | 3179/3179 | 4.951,1 mm |
| Atomstack A24 Ultra 20 W (400 x 365 mm) | laser | grbl | cabo | parar no meio | ✅ parado | 1796/3179 | 3.110,2 mm |
| CNC 3018 com motor 775 (grblHAL, 300 x 180 mm) | cnc | grblhal | cabo | ensaio (só confere) | ✅ ok | 3061/3061 | 0,0 mm |
| CNC 3018 com motor 775 (grblHAL, 300 x 180 mm) | cnc | grblhal | cabo | trabalho inteiro | ✅ ok | 3061/3061 | 3.396,5 mm |
| CNC 3018 com motor 775 (grblHAL, 300 x 180 mm) | cnc | grblhal | cabo | parar no meio | ✅ parado | 1622/3061 | 2.516,1 mm |
| CNC 600 x 400 com tupia de mão (FluidNC) | cnc | fluidnc | cabo | ensaio (só confere) | ✅ ok | 3063/3063 | 0,0 mm |
| CNC 600 x 400 com tupia de mão (FluidNC) | cnc | fluidnc | cabo | trabalho inteiro | ✅ ok | 3063/3063 | 3.396,5 mm |
| CNC 600 x 400 com tupia de mão (FluidNC) | cnc | fluidnc | cabo | parar no meio | ✅ parado | 1776/3063 | 2.604,2 mm |
| Creality Falcon2 22 W (400 x 400 mm) | laser | grbl | cabo | ensaio (só confere) | ✅ ok | 3179/3179 | 0,0 mm |
| Creality Falcon2 22 W (400 x 400 mm) | laser | grbl | cabo | trabalho inteiro | ✅ ok | 3179/3179 | 4.951,1 mm |
| Creality Falcon2 22 W (400 x 400 mm) | laser | grbl | cabo | parar no meio | ✅ parado | 1749/3179 | 3.001,6 mm |
| FoxAlien 4040-XE (400 x 400 mm) | cnc | grbl | cabo | ensaio (só confere) | ✅ ok | 3061/3061 | 0,0 mm |
| FoxAlien 4040-XE (400 x 400 mm) | cnc | grbl | cabo | trabalho inteiro | ✅ ok | 3061/3061 | 3.396,5 mm |
| FoxAlien 4040-XE (400 x 400 mm) | cnc | grbl | cabo | parar no meio | ✅ parado | 1547/3061 | 2.482,2 mm |
| Genmitsu 3018-PROVer V2 (290 x 180 mm, motor 775) | cnc | grbl | cabo | ensaio (só confere) | ✅ ok | 3061/3061 | 0,0 mm |
| Genmitsu 3018-PROVer V2 (290 x 180 mm, motor 775) | cnc | grbl | cabo | trabalho inteiro | ✅ ok | 3061/3061 | 3.396,5 mm |
| Genmitsu 3018-PROVer V2 (290 x 180 mm, motor 775) | cnc | grbl | cabo | parar no meio | ✅ parado | 1745/3061 | 2.595,7 mm |
| Genmitsu 4040-PRO MAX (400 x 400 mm) | cnc | grbl | cabo | ensaio (só confere) | ✅ ok | 3061/3061 | 0,0 mm |
| Genmitsu 4040-PRO MAX (400 x 400 mm) | cnc | grbl | cabo | trabalho inteiro | ✅ ok | 3061/3061 | 3.396,5 mm |
| Genmitsu 4040-PRO MAX (400 x 400 mm) | cnc | grbl | cabo | parar no meio | ✅ parado | 2126/3061 | 2.828,2 mm |
| Laser CO2 40 W (GRBL, 300 x 200 mm) | laser | grbl | cabo | ensaio (só confere) | ✅ ok | 2792/2792 | 0,0 mm |
| Laser CO2 40 W (GRBL, 300 x 200 mm) | laser | grbl | cabo | trabalho inteiro | ✅ ok | 2792/2792 | 4.663,6 mm |
| Laser CO2 40 W (GRBL, 300 x 200 mm) | laser | grbl | cabo | parar no meio | ✅ parado | 1699/2792 | 2.890,1 mm |
| Laser de diodo 10 W (GRBL, 400 x 400 mm) | laser | grbl | cabo | ensaio (só confere) | ✅ ok | 3179/3179 | 0,0 mm |
| Laser de diodo 10 W (GRBL, 400 x 400 mm) | laser | grbl | cabo | trabalho inteiro | ✅ ok | 3179/3179 | 4.951,1 mm |
| Laser de diodo 10 W (GRBL, 400 x 400 mm) | laser | grbl | cabo | parar no meio | ✅ parado | 1794/3179 | 3.106,1 mm |
| Laser de diodo 20 W com ar (GRBL, 400 x 400 mm) | laser | grbl | cabo | ensaio (só confere) | ✅ ok | 3181/3181 | 0,0 mm |
| Laser de diodo 20 W com ar (GRBL, 400 x 400 mm) | laser | grbl | cabo | trabalho inteiro | ✅ ok | 3181/3181 | 4.951,1 mm |
| Laser de diodo 20 W com ar (GRBL, 400 x 400 mm) | laser | grbl | cabo | parar no meio | ✅ parado | 1793/3181 | 3.102,8 mm |
| Laser de diodo 5 W em placa Marlin (não testado) | laser | marlin | cabo | ensaio (só confere) | ✅ sem_ensaio | 0/3197 | 0,0 mm |
| Laser de diodo 5 W em placa Marlin (não testado) | laser | marlin | cabo | trabalho inteiro | ✅ ok | 3197/3197 | 4.951,1 mm |
| Laser de diodo 5 W em placa Marlin (não testado) | laser | marlin | cabo | parar no meio | ✅ parado | 1726/3197 | 2.961,8 mm |
| Longer Ray5 20 W (400 x 365 mm) | laser | grbl | cabo | ensaio (só confere) | ✅ ok | 3179/3179 | 0,0 mm |
| Longer Ray5 20 W (400 x 365 mm) | laser | grbl | cabo | trabalho inteiro | ✅ ok | 3179/3179 | 4.951,1 mm |
| Longer Ray5 20 W (400 x 365 mm) | laser | grbl | Wi-Fi | trabalho inteiro | ✅ ok | 3179/3179 | 4.951,1 mm |
| Longer Ray5 20 W (400 x 365 mm) | laser | grbl | cabo | parar no meio | ✅ parado | 1793/3179 | 3.106,1 mm |
| Ortur Laser Master 3 10 W (400 x 400 mm) | laser | grblhal | cabo | ensaio (só confere) | ✅ ok | 3179/3179 | 0,0 mm |
| Ortur Laser Master 3 10 W (400 x 400 mm) | laser | grblhal | cabo | trabalho inteiro | ✅ ok | 3179/3179 | 4.951,1 mm |
| Ortur Laser Master 3 10 W (400 x 400 mm) | laser | grblhal | Wi-Fi | trabalho inteiro | ✅ ok | 3179/3179 | 4.951,1 mm |
| Ortur Laser Master 3 10 W (400 x 400 mm) | laser | grblhal | cabo | parar no meio | ✅ parado | 1808/3179 | 3.098,7 mm |
| Sculpfun S30 Ultra 22 W (590 x 595 mm) | laser | grbl | cabo | ensaio (só confere) | ✅ ok | 3179/3179 | 0,0 mm |
| Sculpfun S30 Ultra 22 W (590 x 595 mm) | laser | grbl | cabo | trabalho inteiro | ✅ ok | 3179/3179 | 4.951,1 mm |
| Sculpfun S30 Ultra 22 W (590 x 595 mm) | laser | grbl | cabo | parar no meio | ✅ parado | 1790/3179 | 3.094,5 mm |
| Two Trees TTC450 Pro (460 x 460 mm) | cnc | grbl | cabo | ensaio (só confere) | ✅ ok | 3061/3061 | 0,0 mm |
| Two Trees TTC450 Pro (460 x 460 mm) | cnc | grbl | cabo | trabalho inteiro | ✅ ok | 3061/3061 | 3.396,5 mm |
| Two Trees TTC450 Pro (460 x 460 mm) | cnc | grbl | cabo | parar no meio | ✅ parado | 1551/3061 | 2.484,7 mm |
| Two Trees TTS-20 Pro 20 W (418 x 418 mm) | laser | grbl | cabo | ensaio (só confere) | ✅ ok | 3179/3179 | 0,0 mm |
| Two Trees TTS-20 Pro 20 W (418 x 418 mm) | laser | grbl | cabo | trabalho inteiro | ✅ ok | 3179/3179 | 4.951,1 mm |
| Two Trees TTS-20 Pro 20 W (418 x 418 mm) | laser | grbl | Wi-Fi | trabalho inteiro | ✅ ok | 3179/3179 | 4.951,1 mm |
| Two Trees TTS-20 Pro 20 W (418 x 418 mm) | laser | grbl | cabo | parar no meio | ✅ parado | 1733/3179 | 2.961,8 mm |

## Firmware oficial GRBL 1.1h (grbl-sim), rodado no servidor da Filuna

**38 envios, 0 falha(s).**

| Máquina | Tipo | Firmware | Caminho | Teste | Resultado | Linhas | Feito |
|---|---|---|---|---|---|---|---|
| atomstack-a24-ultra | laser | grbl | cabo | ensaio (só confere) | ✅ ok | 3179/3179 | 0,0 mm |
| atomstack-a24-ultra | laser | grbl | cabo | trabalho inteiro | ✅ ok | 3179/3179 | 4.951,5 mm |
| atomstack-a24-ultra | laser | grbl | cabo | parar no meio | ✅ parado | 1591/3179 | 2.729,7 mm |
| cnc-3018-grblhal |  | grblhal | — | outro firmware: fica fora desta rodada | não se aplica | — | — |
| cnc-6040-tupia-fluidnc |  | fluidnc | — | outro firmware: fica fora desta rodada | não se aplica | — | — |
| creality-falcon2-22w | laser | grbl | cabo | ensaio (só confere) | ✅ ok | 3179/3179 | 0,0 mm |
| creality-falcon2-22w | laser | grbl | cabo | trabalho inteiro | ✅ ok | 3179/3179 | 4.959,4 mm |
| creality-falcon2-22w | laser | grbl | cabo | parar no meio | ✅ parado | 1593/3179 | 2.721,0 mm |
| foxalien-4040-xe | cnc | grbl | cabo | ensaio (só confere) | ✅ ok | 3061/3061 | 0,0 mm |
| foxalien-4040-xe | cnc | grbl | cabo | trabalho inteiro | ✅ ok | 3061/3061 | 3.525,1 mm |
| foxalien-4040-xe | cnc | grbl | cabo | parar no meio | ✅ parado | 1532/3061 | 2.627,8 mm |
| genmitsu-3018-prover-v2 | cnc | grbl | cabo | ensaio (só confere) | ✅ ok | 3061/3061 | 0,0 mm |
| genmitsu-3018-prover-v2 | cnc | grbl | cabo | trabalho inteiro | ✅ ok | 3061/3061 | 3.527,3 mm |
| genmitsu-3018-prover-v2 | cnc | grbl | cabo | parar no meio | ✅ parado | 1538/3061 | 2.631,4 mm |
| genmitsu-4040-pro-max | cnc | grbl | cabo | ensaio (só confere) | ✅ ok | 3061/3061 | 0,0 mm |
| genmitsu-4040-pro-max | cnc | grbl | cabo | trabalho inteiro | ✅ ok | 3061/3061 | 3.489,3 mm |
| genmitsu-4040-pro-max | cnc | grbl | cabo | parar no meio | ✅ parado | 1544/3061 | 2.609,3 mm |
| laser-co2-40w | laser | grbl | cabo | ensaio (só confere) | ✅ ok | 2792/2792 | 0,0 mm |
| laser-co2-40w | laser | grbl | cabo | trabalho inteiro | ✅ ok | 2792/2792 | 4.655,0 mm |
| laser-co2-40w | laser | grbl | cabo | parar no meio | ✅ parado | 1402/2792 | 2.228,8 mm |
| laser-diodo-10w | laser | grbl | cabo | ensaio (só confere) | ✅ ok | 3179/3179 | 0,0 mm |
| laser-diodo-10w | laser | grbl | cabo | trabalho inteiro | ✅ ok | 3179/3179 | 4.966,3 mm |
| laser-diodo-10w | laser | grbl | cabo | parar no meio | ✅ parado | 1591/3179 | 2.725,1 mm |
| laser-diodo-20w-ar | laser | grbl | cabo | ensaio (só confere) | ✅ ok | 3181/3181 | 0,0 mm |
| laser-diodo-20w-ar | laser | grbl | cabo | trabalho inteiro | ✅ ok | 3181/3181 | 4.956,2 mm |
| laser-diodo-20w-ar | laser | grbl | cabo | parar no meio | ✅ parado | 1596/3181 | 2.732,2 mm |
| laser-diodo-5w-marlin |  | marlin | — | outro firmware: fica fora desta rodada | não se aplica | — | — |
| longer-ray5 | laser | grbl | cabo | ensaio (só confere) | ✅ ok | 3179/3179 | 0,0 mm |
| longer-ray5 | laser | grbl | cabo | trabalho inteiro | ✅ ok | 3179/3179 | 4.954,9 mm |
| longer-ray5 | laser | grbl | Wi-Fi | trabalho inteiro | ✅ ok | 3179/3179 | 4.956,9 mm |
| longer-ray5 | laser | grbl | cabo | parar no meio | ✅ parado | 1597/3179 | 2.733,1 mm |
| ortur-laser-master-3 |  | grblhal | — | outro firmware: fica fora desta rodada | não se aplica | — | — |
| sculpfun-s30-ultra-22w | laser | grbl | cabo | ensaio (só confere) | ✅ ok | 3179/3179 | 0,0 mm |
| sculpfun-s30-ultra-22w | laser | grbl | cabo | trabalho inteiro | ✅ ok | 3179/3179 | 4.956,3 mm |
| sculpfun-s30-ultra-22w | laser | grbl | cabo | parar no meio | ✅ parado | 1591/3179 | 2.720,8 mm |
| two-trees-ttc450-pro | cnc | grbl | cabo | ensaio (só confere) | ✅ ok | 3061/3061 | 0,0 mm |
| two-trees-ttc450-pro | cnc | grbl | cabo | trabalho inteiro | ✅ ok | 3061/3061 | 3.532,9 mm |
| two-trees-ttc450-pro | cnc | grbl | cabo | parar no meio | ✅ parado | 1534/3061 | 2.630,4 mm |
| two-trees-tts-20-pro | laser | grbl | cabo | ensaio (só confere) | ✅ ok | 3179/3179 | 0,0 mm |
| two-trees-tts-20-pro | laser | grbl | cabo | trabalho inteiro | ✅ ok | 3179/3179 | 4.955,4 mm |
| two-trees-tts-20-pro | laser | grbl | Wi-Fi | trabalho inteiro | ✅ ok | 3179/3179 | 4.961,6 mm |
| two-trees-tts-20-pro | laser | grbl | cabo | parar no meio | ✅ parado | 1591/3179 | 2.723,1 mm |

## Firmware oficial grblHAL (grblHAL Simulator): Ortur Laser Master 3

**4 envios, 0 falha(s).**

| Máquina | Tipo | Firmware | Caminho | Teste | Resultado | Linhas | Feito |
|---|---|---|---|---|---|---|---|
| Ortur Laser Master 3 10 W (400 x 400 mm) | laser | grblhal | cabo | ensaio (só confere) | ✅ ok | 3179/3179 | não medido |
| Ortur Laser Master 3 10 W (400 x 400 mm) | laser | grblhal | cabo | trabalho inteiro | ✅ ok | 3179/3179 | não medido |
| Ortur Laser Master 3 10 W (400 x 400 mm) | laser | grblhal | Wi-Fi | trabalho inteiro | ✅ ok | 3179/3179 | não medido |
| Ortur Laser Master 3 10 W (400 x 400 mm) | laser | grblhal | cabo | parar no meio | ✅ parado | 1592/3179 | não medido |

## Firmware oficial grblHAL (grblHAL Simulator): CNC 3018

**3 envios, 0 falha(s).**

| Máquina | Tipo | Firmware | Caminho | Teste | Resultado | Linhas | Feito |
|---|---|---|---|---|---|---|---|
| CNC 3018 com motor 775 (grblHAL, 300 x 180 mm) | cnc | grblhal | cabo | ensaio (só confere) | ✅ ok | 3061/3061 | não medido |
| CNC 3018 com motor 775 (grblHAL, 300 x 180 mm) | cnc | grblhal | cabo | trabalho inteiro | ✅ ok | 3061/3061 | não medido |
| CNC 3018 com motor 775 (grblHAL, 300 x 180 mm) | cnc | grblhal | cabo | parar no meio | ✅ parado | 1544/3061 | não medido |
