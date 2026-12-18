#!/usr/bin/env bash
# Filuna CAM - teste de ponta a ponta do envio por porta serial (pseudoterminal) e por Wi-Fi (TCP),
# usando o emulador do próprio Filuna CAM como "máquina". Linux e macOS.
# Uso: emulador.sh <filuna-cam> <pasta-do-código> <pasta-de-saída>
set -euo pipefail
CAM="$1"; DIR="$2"; OUT="$3"
mkdir -p "$OUT"
P="$DIR/profiles"
cat > "$OUT/quadrado.gcode" <<'G'
; teste do emulador
G21
G90
M4 S0
G0 X10 Y10
G1 X40 Y10 S600 F1500
G1 X40 Y40
G1 X10 Y40
G1 X10 Y10
M5
G0 X0 Y0
M2
G
falha() { echo "FALHOU: $*"; exit 1; }

# 1) Porta serial (pseudoterminal): a máquina reinicia quando a porta abre, como uma placa com Arduino.
"$CAM" emulador --maquina laser-diodo-10w --pty --uma-vez --velocidade 4 --perfis "$P" --relatorio "$OUT/pty-maquina.json" > "$OUT/pty.txt" &
EMU=$!
for _ in $(seq 50); do grep -q /dev/ "$OUT/pty.txt" 2>/dev/null && break; sleep 0.1; done
PORTA=$(grep -o '/dev/[^ ]*' "$OUT/pty.txt")
"$CAM" enviar "$OUT/quadrado.gcode" --maquina laser-diodo-10w --conexao "usb:$PORTA" --perfis "$P" --relatorio "$OUT/pty-envio.json" 2>/dev/null \
  || falha "envio pela porta serial: $(cat "$OUT/pty-envio.json")"
wait $EMU
grep -q '"comprimento_trabalho_mm":120' "$OUT/pty.txt" || falha "a máquina na porta serial não queimou os 120 mm: $(tail -1 "$OUT/pty.txt")"
grep -q 'Grbl 1.1h' "$OUT/pty-envio.json" || falha "não leu as boas-vindas pela porta serial"

# 2) Wi-Fi (TCP na porta local): placa ESP32 já ligada, sem boas-vindas.
PT=$((20000 + RANDOM % 20000))
"$CAM" emulador --maquina ortur-laser-master-3 --tcp $PT --uma-vez --velocidade 4 --perfis "$P" > "$OUT/tcp.txt" &
EMU=$!
for _ in $(seq 50); do grep -q pronta "$OUT/tcp.txt" 2>/dev/null && break; sleep 0.1; done
"$CAM" enviar "$OUT/quadrado.gcode" --maquina ortur-laser-master-3 --conexao "wifi:127.0.0.1:$PT" --perfis "$P" --relatorio "$OUT/tcp-envio.json" 2>/dev/null \
  || falha "envio pelo Wi-Fi: $(cat "$OUT/tcp-envio.json")"
wait $EMU
grep -q '"comprimento_trabalho_mm":120' "$OUT/tcp.txt" || falha "a máquina no Wi-Fi não queimou os 120 mm: $(tail -1 "$OUT/tcp.txt")"
grep -q '"buffer_rx": 1024' "$OUT/tcp-envio.json" || falha "não leu o buffer de 1024 do grblHAL"

# 3) Ensaio na máquina ($C): confere cada linha sem mover nem acender, e acha a linha errada.
sed 's/^G1 X40 Y40$/G1 X40 Y40 Q3/' "$OUT/quadrado.gcode" > "$OUT/quadrado-errado.gcode"
for caso in quadrado quadrado-errado; do
  "$CAM" emulador --maquina laser-diodo-10w --pty --uma-vez --velocidade 4 --perfis "$P" > "$OUT/ensaio-$caso.txt" &
  EMU=$!
  for _ in $(seq 50); do grep -q /dev/ "$OUT/ensaio-$caso.txt" 2>/dev/null && break; sleep 0.1; done
  PORTA=$(grep -o '/dev/[^ ]*' "$OUT/ensaio-$caso.txt")
  "$CAM" enviar "$OUT/$caso.gcode" --maquina laser-diodo-10w --conexao "usb:$PORTA" --perfis "$P" --ensaio \
    --relatorio "$OUT/ensaio-$caso.json" 2>/dev/null || true
  wait $EMU
  grep -q '"comprimento_trabalho_mm":0' "$OUT/ensaio-$caso.txt" || falha "no ensaio a máquina não podia queimar nada"
done
grep -q '"codigo": "ok"' "$OUT/ensaio-quadrado.json" || falha "ensaio do quadrado: $(cat "$OUT/ensaio-quadrado.json")"
grep -q '"saiu_do_modo": true' "$OUT/ensaio-quadrado.json" || falha "a máquina não saiu do modo de ensaio"
grep -q '"codigo": "ensaio_erros"' "$OUT/ensaio-quadrado-errado.json" || falha "o ensaio não achou a linha errada"
grep -q '"texto": "G1 X40 Y40 Q3"' "$OUT/ensaio-quadrado-errado.json" || falha "o ensaio não apontou a linha errada"
echo "ok: porta serial, Wi-Fi e ensaio na máquina"
