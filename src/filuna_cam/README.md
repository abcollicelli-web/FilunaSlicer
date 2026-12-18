# Filuna CAM: motor de laser e CNC do Filuna Slicer

Motor próprio da Filuna 3D que transforma um desenho (SVG) ou uma foto (PNG) em G-code para
gravadoras a laser (diodo, CO₂, fibra) e fresadoras CNC. Segue a regra V2 do fatiador: é um
programa separado, sem tela, que o Filuna Slicer chama. Ele também **envia** o G-code para a
máquina pelo cabo USB ou pelo Wi-Fi e traz uma **máquina virtual** para testar sem máquina.
Ainda **não está ligado** à interface nem à compilação principal do fatiador
(`src/CMakeLists.txt` não inclui esta pasta). Os esboços da tela estão em `tela/`.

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
sudo apt install cmake g++ libpng-dev libtbb-dev
cmake -S src/filuna_cam -B build-cam -DFILUNA_CAM_TESTS=ON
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
P=src/filuna_cam/profiles
./build-cam/filuna-cam gerar src/filuna_cam/exemplos/chaveiro-laser.json -o chaveiro.gcode \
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
  local), pausar, continuar e parar, e os 16 perfis de máquina inteiros na máquina virtual.
- **Não testado:** nenhuma máquina física; nenhuma placa Marlin real; o envio pelo cabo e pelo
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
| oneTBB (tbbmalloc) | exigido pelo Clipper2 do Orca | Apache-2.0 |
