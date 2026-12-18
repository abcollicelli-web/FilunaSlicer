# Filuna CAM: motor de laser e CNC do Filuna Slicer

Motor próprio da Filuna 3D que transforma um desenho (SVG) ou uma foto (PNG) em G-code para
gravadoras a laser (diodo, CO₂, fibra) e fresadoras CNC. Segue a regra V2 do fatiador: é um
programa separado, sem tela, que o Filuna Slicer chama. Ele também **envia** o G-code para a
máquina pelo cabo USB ou pelo Wi-Fi e traz uma **máquina virtual** para testar sem máquina.
Ainda **não está ligado** à interface nem à compilação principal do fatiador
(`src/CMakeLists.txt` não inclui esta pasta). Os esboços da tela estão em `tela/`.

A pesquisa, o catálogo de máquinas, os testes simulados, os resultados e as fotos estão documentados
na pasta de cima: [`../README.md`](../README.md).

## O que ele faz

| Parte | Laser | CNC |
|---|---|---|
| Operações | linha (corte e marcação), preenchimento, imagem | perfil (fora, dentro, sobre), bolsão, furo |
| Cuidados automáticos | kerf, recortes de dentro antes do contorno, abas, overscan calculado pela aceleração, linhas repetidas removidas | rampa de entrada, abas automáticas em corte passante, níveis em ordem, furo com bicadas |
| Ajuste de potência | energia por milímetro (J/mm, J/mm²) por material e tipo de laser | avanço por carga de cavaco e velocidade de corte, limitado pela máquina |
| Avisos e bloqueios | material proibido (ex.: PVC), operação que o laser não faz, fora da mesa, contorno aberto | fresa curta (sugere outra), passada funda, corte na mesa, fresa que não cabe, cantos sem alcance |
| Saída | G-code GRBL (M4 dinâmico) e Marlin | G-code GRBL/grblHAL/FluidNC, troca de ferramenta com pausa ou arquivos separados |
| Extras | grade de teste de material (potência × velocidade com números gravados) | tempo estimado com aceleração |
| Enviar | GRBL 1.1, grblHAL, FluidNC e Marlin, pelo cabo USB ou Wi-Fi, com pausar, continuar e parar | o mesmo, com pausa na troca de fresa |

Cada trabalho gera também uma **prévia SVG** com a marca Filuna e um **relatório JSON** com
mensagens, camadas, arquivos e tempo.

## Compilar e testar (Linux)

```bash
sudo apt install cmake g++ libpng-dev libtbb-dev   # libtbb-dev é opcional (sem ela usa compat/oneapi)
cmake -S motores-cnc-e-laser/codigo -B build-cam -DFILUNA_CAM_TESTS=ON
cmake --build build-cam -j8
cd build-cam && ctest --output-on-failure
```

Testes: `unidade` (33 testes, 4253 conferências), `perfis` (valida todos os perfis),
`exemplos` (gera os 3 exemplos e compara com `tests/golden`) e `emulador` (Linux e macOS:
envia um trabalho pela porta serial de mentira e pelo Wi-Fi local para a máquina virtual). Para atualizar os arquivos de
referência depois de uma mudança conferida, rode o script `tests/exemplos.cmake` com
`cmake -DATUALIZAR=1 -DCAM=... -DDIR=... -DOUT=... -P tests/exemplos.cmake`.

## Usar

```bash
P=motores-cnc-e-laser/codigo/profiles
./build-cam/filuna-cam gerar motores-cnc-e-laser/codigo/exemplos/chaveiro-laser.json -o chaveiro.gcode \
    --perfis $P --previa chaveiro.svg --relatorio chaveiro.json
./build-cam/filuna-cam teste-material --perfis $P --maquina laser-diodo-10w -o grade.gcode --previa grade.svg
./build-cam/filuna-cam listar maquinas --perfis $P
./build-cam/filuna-cam validar-perfis --perfis $P
```

### Enviar para a máquina

```bash
# máquina virtual (não precisa de máquina): confere, envia e desenha o que foi feito
./build-cam/filuna-cam enviar chaveiro.gcode --maquina creality-falcon2-22w --conexao virtual \
    --perfis $P --referenciar --relatorio envio.json --resultado feito.svg
# máquina de verdade
./build-cam/filuna-cam enviar chaveiro.gcode --maquina ortur-laser-master-3 --conexao usb:/dev/ttyUSB0 --perfis $P
./build-cam/filuna-cam enviar chaveiro.gcode --maquina two-trees-tts-20-pro --conexao wifi:192.168.4.1 --perfis $P
```

Antes de mandar a primeira linha, o Filuna lê a máquina (`$I`, `$$`) e para se: o modo laser
(`$32`) não bate com o trabalho, a máquina está travada (`--destravar` ou `--referenciar`
resolvem), o trabalho não cabe na mesa ou uma linha é longa demais. A potência é ajustada
sozinha quando o máximo da máquina (`$30`) é outro. Durante o envio: `--json` dá os eventos em
linhas JSON e `--controle` aceita `pausar`, `continuar` e `parar` pela entrada (é assim que a
tela vai falar com ele). Erro de G-code e alarme param tudo e dizem a linha e o motivo.

### Máquina virtual

Responde como uma placa de verdade: boas-vindas, `?`, `$$`, `$I`, memória de 128 letras (1024 no
grblHAL), erros e alarmes com o mesmo número, modo laser, fins de curso, pausa (`!`, `~`, `M0`) e,
no Marlin, número de linha com conferência, `Resend`, `ok` e `busy`. Ela também desenha o que
"fez" e avisa coisas que a máquina real não avisa (fresa entrando com o motor parado, laser
ligado andando parado).

```bash
./build-cam/filuna-cam emulador --maquina laser-diodo-10w --pty          # vira uma porta /dev/pts/N
./build-cam/filuna-cam emulador --maquina ortur-laser-master-3 --tcp 2323 # vira um Wi-Fi em 127.0.0.1
```

Assim outro programa de envio também pode ser ligado nela para comparar (isso não foi testado).

### Testes simulados (do começo ao fim)

`tests/rodar_testes_simulados.sh` gera o mesmo trabalho para cada máquina do catálogo com perfil
(chaveiro no laser, porta-copo na CNC) e manda de três jeitos: `ensaio` (a placa só confere,
`$C`, nada mexe nem queima), `tudo` (o trabalho inteiro) e `parar` (para no meio). Ele roda duas vezes:

1. na máquina virtual do Filuna (`tests/maquinas_simuladas.py`, todas as 16 máquinas);
2. no firmware oficial compilado para o computador (`tests/simulador_oficial.py`): o
   [grbl-sim](https://github.com/grbl/grbl-sim) com o GRBL 1.1h de verdade, ou o
   [grblHAL Simulator](https://github.com/grblHAL/Simulator) (`--placa grblhal`). O Filuna fala
   com a placa como falaria pelo cabo, e o teste soma o que o laser queimou nos passos do motor.

```bash
tests/rodar_testes_simulados.sh build-cam/filuna-cam /tmp/saida /caminho/grbl_sim.exe
python3 tests/simulador_oficial.py /caminho/grblHAL_sim build-cam/filuna-cam profiles \
    /tmp/saida/matriz /tmp/saida/grblhal --velocidade 2 --placa grblhal ortur-laser-master-3
```

Cuidados: o grbl-sim roda a placa em duas linhas de execução, então ele fica preso a um núcleo
(`taskset`, como a placa de verdade, que tem um processador só); o grblHAL não precisa disso
(`FILUNA_FIXAR=0/1` muda). O simulador do GRBL não passa de uns 30 mil passos por segundo, então
só no teste a velocidade máxima fica limitada a 20 mil passos por segundo (anotado em
`velocidade_limitada`). O grblHAL Simulator não grava a potência do laser nos passos, então lá
o comprimento queimado aparece como "não medido". Marlin não tem modo de conferir: o ensaio dá
`sem_ensaio` e não conta como falha.

### Máquinas caseiras

`profiles/catalogo-maquinas.json` tem 31 máquinas pesquisadas em manuais, lojas, GitHub e fóruns
(como se conectam, firmware, área, preço de referência e fontes; o que foi deduzido fica em
`inferido`). Das que usam GRBL, 10 já têm perfil próprio em `profiles/maquinas` e passaram
inteiras na máquina virtual: Sculpfun S30 Ultra, Creality Falcon2, Two Trees TTS-20 Pro, Ortur
Laser Master 3, Longer Ray5, Atomstack A24 Ultra, Genmitsu 3018-PROVer V2 e 4040-PRO MAX, Two
Trees TTC450 Pro e FoxAlien 4040-XE.

Saída do programa: 0 deu certo, 2 o trabalho tem erro (não grava G-code, a não ser com
`--forcar`), 1 não conseguiu ler um arquivo.

## Formato do trabalho

```json
{
  "titulo": "Chaveiro Filuna (laser)",
  "maquina": "laser-diodo-10w",
  "desenho": "chaveiro-laser.svg",
  "posicao": {"ancora": "desenho", "x_mm": 20, "y_mm": 20},
  "camadas": [
    {"nome": "Cortar", "cor": "#ff0000", "operacao": "linha", "material": "compensado-3mm",
     "acao": "corte", "kerf_mm": 0.15, "abas": {"quantidade": 2, "largura_mm": 0.4}}
  ]
}
```

Cada cor do SVG vira uma camada. Potência e velocidade podem vir escritas na camada
(`potencia_pct`, `velocidade_mm_s`) ou sair do material. Veja os três exemplos em `exemplos/`.

## Perfis

- `profiles/maquinas`: tamanho da mesa, firmware, tipo e potência do laser, rotação, avanço e
  aceleração. Um perfil pode herdar de outro (`"herda"`); os que começam com `_` são só base.
- `profiles/materiais`: energia por tipo de laser e por ação; carga de cavaco para CNC;
  `"proibido"` bloqueia (PVC solta cloro), `"nao_faz"` e `"aviso"` por tipo de laser.
- `profiles/ferramentas`: fresas e brocas (diâmetro, cortes, comprimento útil).

Os valores dos materiais são **pontos de partida**, não medidos em máquina. Antes de um
trabalho grande, o cliente faz a grade de teste.

## O que foi e o que não foi testado

- Testado: compilação no Linux (g++), os 33 testes de unidade, validação dos perfis, os 3
  exemplos com G-code de referência, a grade de teste, a conferência visual das prévias, o
  envio para a máquina virtual pelos três caminhos (direto, porta serial de mentira e Wi-Fi
  local), pausar, continuar e parar, e os 16 perfis de máquina inteiros na máquina virtual
  (51 envios, 0 falhas). No firmware oficial compilado para o computador: 12 máquinas no GRBL
  1.1h (38 envios: ensaio, trabalho inteiro, Wi-Fi e parar no meio, 0 falhas, com o
  comprimento queimado batendo com o plano) e 2 no grblHAL (Ortur Laser Master 3 e CNC 3018,
  7 envios, 0 falhas). A rodada completa também rodou no servidor da Filuna numa pasta isolada,
  já apagada. Compilação sem a biblioteca TBB (usa `compat/`).
- **Não testado:** nenhuma máquina física; nenhuma placa Marlin real; FluidNC e Marlin no firmware
  oficial (só na máquina virtual); no grblHAL o comprimento queimado não é medido; o envio pelo cabo e pelo
  Wi-Fi no Windows (o código existe, mas não foi compilado nem rodado lá); compilação no
  Windows (MSVC); ligação com a tela do fatiador (a tela é só esboço). Os arquivos de
  referência podem mudar um pouco entre compiladores.

## Origem e licenças

Código escrito pela Filuna 3D (AGPL-3.0, como o fatiador). Para desenhar as funções, foram
lidos só os **manuais públicos** do LightBurn e do VCarve Pro e documentação aberta de GRBL e
Marlin. Nenhum código, texto, ícone ou imagem desses programas foi usado, e nenhum programa
foi descompilado.

Bibliotecas usadas, todas já presentes em `deps_src` ou no sistema:

| Biblioteca | Para quê | Licença |
|---|---|---|
| Clipper2 | deslocar e recortar contornos | BSL-1.0 |
| nlohmann/json | ler perfis e trabalhos | MIT |
| nanosvg | ler SVG | zlib |
| libpng | ler PNG | libpng |
| oneTBB (tbbmalloc) | exigido pelo Clipper2 do Orca (opcional: sem ele usa `compat/`) | Apache-2.0 |

Só nos testes simulados (baixados e compilados à parte, nunca dentro do Filuna): grbl-sim e
GRBL 1.1h (GPL-3.0) e grblHAL Simulator (GPL-3.0).
