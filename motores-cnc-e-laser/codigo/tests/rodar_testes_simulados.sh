#!/usr/bin/env bash
# Filuna CAM - roda todos os testes simulados de uma vez (é o que a tela "Testes simulados" mostra).
# Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#
# Uso: rodar_testes_simulados.sh <filuna-cam> <pasta de saída> [grbl_sim.exe]
#
# 1. Gera o trabalho de exemplo para cada máquina dos perfis (laser: exemplos/chaveiro-laser.json,
#    fresadora: exemplos/porta-copo-cnc.json) e manda para a máquina virtual (pasta matriz/).
# 2. Roda tests/maquinas_simuladas.py: cada máquina pelo cabo e pelo Wi-Fi simulados, com ensaio,
#    trabalho inteiro e parar no meio (pasta virtual/).
# 3. Se receber o grbl_sim.exe (simulador oficial do GRBL 1.1h, github.com/grbl/grbl-sim compilado com
#    github.com/gnea/grbl), roda tests/simulador_oficial.py com as máquinas GRBL (pasta grbl-oficial/).
# Nada aqui liga uma máquina de verdade.
set -euo pipefail

CAM=$(readlink -f "$1")
SAIDA=$(readlink -m "$2")
SIM=${3:+$(readlink -f "$3")}
DIR=$(cd "$(dirname "$0")/.." && pwd)
PERFIS="$DIR/profiles"
MATRIZ="$SAIDA/matriz"

mkdir -p "$MATRIZ"
cp "$DIR/exemplos/chaveiro-laser.svg" "$DIR/exemplos/porta-copo-cnc.svg" "$MATRIZ/"

for perfil in "$PERFIS"/maquinas/*.json; do
  id=$(basename "$perfil" .json)
  [[ $id == _* ]] && continue
  modelo=$(python3 -c 'import json,sys; print("chaveiro-laser" if "laser" in json.load(open(sys.argv[1])) else "porta-copo-cnc")' "$perfil")
  python3 -c 'import json,sys; d=json.load(open(sys.argv[1])); d["maquina"]=sys.argv[2]; json.dump(d, open(sys.argv[3],"w"), ensure_ascii=False, indent=2)' \
    "$DIR/exemplos/$modelo.json" "$id" "$MATRIZ/$id.json"
  ( cd "$MATRIZ" && "$CAM" gerar "$id.json" -o "$id.gcode" --perfis "$PERFIS" --relatorio "$id-plano.json" > "$id-gerar.txt" )
  "$CAM" enviar "$MATRIZ/$id.gcode" --maquina "$id" --perfis "$PERFIS" --conexao virtual --referenciar \
    --relatorio "$MATRIZ/$id-envio.json" --resultado "$MATRIZ/$id-feito.svg" > /dev/null
  echo "trabalho pronto: $id"
done

python3 "$DIR/tests/maquinas_simuladas.py" "$CAM" "$PERFIS" "$MATRIZ" "$SAIDA/virtual"
if [[ -n $SIM ]]; then
  python3 "$DIR/tests/simulador_oficial.py" "$SIM" "$CAM" "$PERFIS" "$MATRIZ" "$SAIDA/grbl-oficial" --velocidade 2
fi
