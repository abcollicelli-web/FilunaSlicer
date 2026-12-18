# Catálogo de máquinas caseiras pesquisadas

Pesquisa feita em 2026-12-18 em páginas dos fabricantes, manuais, GitHub e fóruns (LightBurn, CNCzone e outros).
Fonte completa, com links e o que foi deduzido (campo `inferido`): [`codigo/profiles/catalogo-maquinas.json`](../codigo/profiles/catalogo-maquinas.json).

O preço é **só referência** do dia da pesquisa (loja e data estão no JSON). Ele não aparece na tela do Filuna.

## Como essas máquinas se conectam

- **Cabo USB:** Quase todas as máquinas GRBL usam USB-serial a 115200 baud (confirmado: Genmitsu 3018 manual; TTC450 review; Ortur padrão 115200, aceita até 921600). Chips: CH340/CH341 (Genmitsu, Two Trees, Longer, Creality A1 Pro) ou USB nativo (Ortur LM3 em ESP32-S2, 'driverless'). Longer Ray5: precisou ligar chave DTR.
- **Wi-Fi:** ESP32 domina. LightBurn usa porta TCP 23 por padrão e sugere 8080 se falhar. Two Trees TTS-20 Pro: AP próprio + web UI em 192.168.4.1. Longer Ray5: ESP3D na porta 8848. Ortur: STA + WebUI + FTP. Atomstack/Algolaser/NEJE/Creality: Wi-Fi ou Bluetooth geralmente via app próprio, telnet não garantido.
- **Cartão de memória:** Comum para trabalho offline (Sculpfun S30 Pro Max, Falcon2 TF, TTS-20 Pro, Ortur, Longer, TTC450, FoxAlien com tela offline). Caminho 'so_arquivo' universal: gerar .nc/.gcode.
- **Aplicativos dos fabricantes:** Apps próprios: AtomStack App, AlgoLaser APP, NEJE App, Falcon Design Space/Creality Workspace, LaserPecker Design Space, xTool Studio/XCS, Snapmaker Luban, Makera Controller, Genmitsu App.

**Firmwares mais comuns:** GRBL 1.1 (f/h) e Grbl_ESP32 são maioria nos lasers de diodo; grblHAL aparece em Ortur LM3 e WorkBee; CNC hobby chinesas usam GRBL 1.1h em placas 32-bit. Smoothieware: Carvera (e placa upgrade do K40+). Proprietários: xTool, Snapmaker, Stepcraft (WinPC-NC/UCCNC).

**Máquinas com jeito fechado de conversar:**

- **xTool F1/P2/F2:** protocolo nativo xTool; USB aparece como rede RNDIS (172.25.3.1), xTool Studio usa TCP 28900. LightBurn 2.2 implementou suporte nativo.
- **xTool D1 Pro:** USB funciona como dispositivo GRBL no LightBurn (perfil .lbdev); Wi-Fi = upload HTTP POST na porta 8080 em /cnc/data?filetype=1.
- **xTool M1:** somente XCS; G-code de fora precisa ser importado no XCS.
- **LaserPecker LP4:** GRBL com M-codes próprios (M3011 escolhe laser 1064nm); Bluetooth exige dongle no PC.
- **Snapmaker:** firmware próprio (Snapmaker2-Controller) e Luban; Ray é GRBL padrão.
- **OMTech K40+:** controladora de fábrica não GRBL (LaserDRW/CorelLaser); precisa upgrade de placa.
- **Stepcraft:** WinPC-NC ou UCCNC.
- **NEJE:** precisa trocar para modo GRBL no software NEJE.

## Gravadoras a laser (18)

| Máquina | Área | Firmware | Conexão | Como o Filuna fala com ela | Perfil Filuna | Preço de referência |
|---|---|---|---|---|---|---|
| Sculpfun S30 Ultra 22W | 590 × 595 mm | Grbl_ESP32 | USB | GRBL padrão (envio direto) | ✅ `sculpfun-s30-ultra-22w` | € 519,99 |
| Sculpfun S30 Pro Max 20W (substitui S30 Pro 10W) | 370 × 360 mm | Grbl_ESP32 | USB, cartão | GRBL padrão (envio direto) | — | US$ 479,99 |
| Atomstack A24 Ultra (20W) | 400 × 365 mm | GRBL 1.1h | USB, Wi-Fi, app próprio | GRBL padrão (envio direto) | ✅ `atomstack-a24-ultra` | US$ 369,00 |
| Creality Falcon2 22W (e Falcon2 Pro 22W) | 400 × 400 mm | GRBL 1.1f | USB, cartão, app próprio | GRBL padrão (envio direto) | ✅ `creality-falcon2-22w` | € 849,00 / US$ 1.199,00 |
| Creality Falcon A1 Pro 20W (e A1 10W) | 358 × 268 mm | GRBL | USB, Wi-Fi, app próprio | GRBL padrão (envio direto) | — | € 849,00 |
| Two Trees TS2 (10W/20W) | 450 × 450 mm | GRBL | USB, Wi-Fi, app próprio | GRBL padrão (envio direto) | — | R$ 3.741,00 |
| Two Trees TTS-20 Pro 20W | 418 × 418 mm | GRBL | USB, Wi-Fi, cartão, app próprio | GRBL padrão (envio direto) | ✅ `two-trees-tts-20-pro` | R$ 2.643,00 / € 406,56 / US$ 499,00 |
| Ortur Laser Master 3 (LU2-10A / LU3-20A) | 400 × 400 mm | grblHAL 1.1f | USB, Wi-Fi, cartão | GRBL padrão (envio direto) | ✅ `ortur-laser-master-3` | sem preço na página |
| Longer Ray5 10W / 20W | 400 × 365 mm | Grbl_ESP32 1.3a | USB, Wi-Fi, cartão, app próprio | GRBL padrão (envio direto) | ✅ `longer-ray5` | US$ 159,99 |
| Snapmaker Ray 20W / 40W | 400 × 600 mm | GRBL | USB, Wi-Fi, app próprio | GRBL padrão (envio direto) | — | sem preço na página |
| xTool D1 Pro (10W/20W) | 430 × 400 mm | proprietário com modo compatível GRBL via USB | USB, Wi-Fi, app próprio | GRBL padrão (envio direto) | — | sem preço na página |
| xTool F1 (10W diodo + 2W IR 1064nm) | 115 × 115 mm | proprietário | USB, Wi-Fi, app próprio | ainda não (jeito fechado) | — | US$ 1.099,00 |
| xTool M1 (10W diodo + lâmina) | ? | proprietário | USB, Wi-Fi, app próprio | só arquivo (.nc/.gcode) | — | R$ 9.262,00 |
| LaserPecker LP4 (10W 450nm + 2W 1064nm) | 160 × 120 mm | GRBL com M-codes próprios | USB, app próprio | GRBL padrão (envio direto) | — | R$ 16.544,70 |
| AlgoLaser Alpha MK2 20W | 440 × 415 mm | não informado | USB, Wi-Fi, app próprio | GRBL padrão (envio direto) | — | US$ 929,00 |
| AlgoLaser DIY KIT MK2 / MK3 (10W-20W) | 400 × 400 mm | não informado | USB, Wi-Fi, app próprio | GRBL padrão (envio direto) | — | R$ 2.417,07 / US$ 569,00 |
| NEJE Max 4 / Max4 V2 (E80 20W+) | 700 × 460 mm | NEJE com 'modo GRBL' selecionável | USB, app próprio | GRBL padrão (envio direto) | — | US$ 803,64 |
| OMTech K40+ 40W/45W CO2 | 300 × 200 mm | não informado; FAQ diz que o modelo base usa LaserDRW/CorelLaser | USB | ainda não (jeito fechado) | — | US$ 649,99 |

## Fresadoras CNC (13)

| Máquina | Área | Firmware | Conexão | Como o Filuna fala com ela | Perfil Filuna | Preço de referência |
|---|---|---|---|---|---|---|
| SainSmart (Genmitsu) 3018-PROVer V2 | 290 × 180 × 40 mm | GRBL 1.1h | USB, app próprio | GRBL padrão (envio direto) | ✅ `genmitsu-3018-prover-v2` | R$ 2.032,88 / US$ 269,00 |
| SainSmart (Genmitsu) 4040-PRO MAX | 400 × 400 × 78 mm | GRBL | USB, app próprio | GRBL padrão (envio direto) | ✅ `genmitsu-4040-pro-max` | US$ 959,00 |
| Two Trees TTC450 Pro | 460 × 460 × 80 mm | GRBL | USB, Wi-Fi, cartão | GRBL padrão (envio direto) | ✅ `two-trees-ttc450-pro` | R$ 4.031,00 / € 439,00 |
| FoxAlien Masuter Pro | 400 × 400 × 60 mm | GRBL | USB | GRBL padrão (envio direto) | — | US$ 599,99 |
| FoxAlien 4040-XE (e XE Pro) | 400 × 400 × 55 mm | GRBL | USB | GRBL padrão (envio direto) | ✅ `foxalien-4040-xe` | US$ 899,00 |
| Carbide 3D Shapeoko 5 Pro (4x2 / 4x4) | 1219 × 610 mm | GRBL | USB, app próprio | GRBL padrão (envio direto) | — | US$ 3.550,00 |
| Sienci Labs LongMill MK2.5 (sucessor do MK2) | 762 × 762 × 125 mm | SuperLongBoard | USB, app próprio | GRBL padrão (envio direto) | — | sem preço na página |
| Snapmaker Artisan (3-em-1, módulo CNC 200W) | 400 × 400 mm | proprietário Snapmaker | USB, Wi-Fi, app próprio | só arquivo (.nc/.gcode) | — | US$ 1.799,00 |
| Snapmaker 2.0 (A250T/A350T) | ? | Snapmaker2-Controller | USB, Wi-Fi, app próprio | só arquivo (.nc/.gcode) | — | sem preço na página |
| Makera Carvera Air | 300 × 200 × 130 mm | baseado em Smoothieware v1 | USB, Wi-Fi, app próprio | só arquivo (.nc/.gcode) | — | US$ 2.199,00 |
| Stepcraft D.420 (kit) | 298 × 415 × 132 mm | proprietário | USB, app próprio | só arquivo (.nc/.gcode) | — | € 1.399,00 |
| Mekanika EVO (S/M/L) | 630 × 630 mm | não informado na página | ? | só arquivo (.nc/.gcode) | — | € 2.693,00 |
| Ooznest WorkBee Z2 1500x1500 | 1500 × 1500 mm | grblHAL | Wi-Fi, app próprio | GRBL padrão (envio direto) | — | sem preço na página |

## Perfis genéricos (sem marca)

Além das 10 máquinas com perfil próprio, há 6 perfis genéricos para testar todos os firmwares: laser de diodo 10 W, laser de diodo 20 W com ar, laser de diodo 5 W com Marlin, laser CO₂ 40 W, CNC 3018 com grblHAL e CNC 6040 com tupia e FluidNC.
