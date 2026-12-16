#!/usr/bin/env python3
"""Filuna — emulador do Modo LAN da Anycubic (linha Kobra 3 / S1) para o laboratório.

Imita o que o FilunaAnycubicLanAgent conversa com a impressora:
  - /info (GET) e /ctrl (POST) na porta 18910: aperto de mão com o token, credenciais do broker cifradas em
    AES-128-CBC (chave = token[16:32], iv = token local) — o mesmo formato que o agente decifra;
  - broker MQTT/TLS na porta 9883 (mosquitto, usuário e senha): grava cada comando que chega em
    anycubic/anycubicCloud/v1/web/printer/<modelo>/<aparelho>/<tipo> e responde no .../printer/public/.../<tipo>/report
    como a impressora: luz (resposta de control com o estado novo), caixa de cores ACE com 4 entradas, info parada.

Formatos das respostas: anycubic_ha_local/research/PROTOCOL-VALIDATED.md (capturas reais). O emulador não inventa
comando: o que a impressora não tem (extrusão pelo Wi-Fi) fica só gravado.

Uso: anycubic_lan.py --ip 0.0.0.0 --log comandos.jsonl  (precisa de mosquitto, python3-paho-mqtt e python3-cryptography)
"""
import argparse
import base64
import hashlib
import http.server
import json
import os
import subprocess
import tempfile
import threading
import time
import uuid

from cryptography.hazmat.primitives import padding
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
import paho.mqtt.client as mqtt

PREFIXO = "anycubic/anycubicCloud/v1"
MODELO_ID = "20025"
APARELHO = "EMUKOBRA3V2000000000000000000001"
SERIE = "ACEMU0001KOBRA3V2"
TOKEN = "f1lun4t0k3n0123456789abcdefABCDEF"  # 33 caracteres; o agente pede ao menos 32
USUARIO, SENHA = "emu", "senha-do-broker"


def md5(s):
    return hashlib.md5(s.encode()).hexdigest()


def cifrar(claro: bytes, chave: bytes, iv: bytes) -> str:
    p = padding.PKCS7(128).padder()
    dados = p.update(claro) + p.finalize()
    e = Cipher(algorithms.AES(chave), modes.CBC(iv)).encryptor()
    return base64.b64encode(e.update(dados) + e.finalize()).decode()


def log(a, evento, **dados):
    with open(a.log, "a") as f:
        f.write(json.dumps({"em": time.time(), "evento": evento, **dados}, ensure_ascii=False) + "\n")


def servidor_http(a, ip_publico):
    class H(http.server.BaseHTTPRequestHandler):
        def log_message(self, *x):
            pass

        def responder(self, corpo, st=200):
            b = json.dumps(corpo).encode()
            self.send_response(st)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(b)))
            self.end_headers()
            self.wfile.write(b)

        def do_GET(self):
            if self.path.startswith("/info"):
                log(a, "info")
                return self.responder({"modelId": MODELO_ID, "cn": SERIE, "modelName": "Anycubic Kobra 3 V2", "token": TOKEN,
                                       "ctrlInfoUrl": f"http://{ip_publico}:18910/ctrl", "ctrlType": "lan"})
            self.responder({"code": 404}, 404)

        def do_POST(self):
            if not self.path.startswith("/ctrl"):
                return self.responder({"code": 404}, 404)
            q = dict(x.split("=", 1) for x in self.path.split("?", 1)[1].split("&") if "=" in x) if "?" in self.path else {}
            certo = md5(md5(TOKEN[:16]) + q.get("ts", "") + q.get("nonce", ""))
            if q.get("sign") != certo:
                log(a, "ctrl_recusado")
                return self.responder({"code": 401, "message": "sign"})
            local = uuid.uuid4().hex[:16]
            info = json.dumps({"broker": f"mqtts://{ip_publico}:9883", "username": USUARIO, "password": SENHA,
                               "deviceId": APARELHO}).encode()
            log(a, "ctrl_ok")
            self.responder({"code": 200, "data": {"info": cifrar(info, TOKEN[16:32].encode(), local.encode()), "token": local}})

    http.server.ThreadingHTTPServer((a.ip, 18910), H).serve_forever()


def broker(pasta):
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "2", "-subj", "/CN=kobra-emu",
                    "-keyout", f"{pasta}/k.pem", "-out", f"{pasta}/c.pem"], check=True, capture_output=True)
    subprocess.run(["mosquitto_passwd", "-b", "-c", f"{pasta}/senhas", USUARIO, SENHA], check=True)
    with open(f"{pasta}/m.conf", "w") as f:
        f.write(f"user root\nper_listener_settings true\nlistener 9883 0.0.0.0\ncertfile {pasta}/c.pem\nkeyfile {pasta}/k.pem\n"
                f"allow_anonymous false\npassword_file {pasta}/senhas\nlistener 1884 127.0.0.1\nallow_anonymous true\n")
    return subprocess.Popen(["mosquitto", "-c", f"{pasta}/m.conf"])


def impressora(a):
    estado = {"luz": 0, "caixa": [{"index": i, "status": 5, "type": "PLA", "color": [[255, 0, 0], [0, 255, 0], [0, 0, 255], [255, 255, 0]][i]}
                                   for i in range(4)], "carregada": -1}
    base_rep = f"{PREFIXO}/printer/public/{MODELO_ID}/{APARELHO}"
    c = (mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="kobra-emu") if hasattr(mqtt, "CallbackAPIVersion")
         else mqtt.Client(client_id="kobra-emu"))   # paho 1.x (Ubuntu 24.04) ou 2.x

    def relatar(tipo, acao, data):
        c.publish(f"{base_rep}/{tipo}/report", json.dumps({"type": tipo, "action": acao, "timestamp": int(time.time() * 1000),
                                                           "msgid": uuid.uuid4().hex, "state": "done", "code": 200, "msg": "done",
                                                           "data": data}))

    def caixa():
        return {"multi_color_box": [{"id": 0, "status": 1, "model_id": 40001, "auto_feed": 0, "loaded_slot": estado["carregada"],
                                     "feed_status": {"code": 200, "type": -1, "current_status": -1, "slot_index": -1},
                                     "slots": [{"index": s["index"], "status": s["status"], "type": s["type"], "color": s["color"],
                                                "sku": "", "icon_type": 0, "edit_status": 0, "consumables_percent": 100} for s in estado["caixa"]]}]}

    def chegou(cl, ud, m):
        try:
            p = json.loads(m.payload)
        except ValueError:
            return
        tipo, acao, data = p.get("type"), p.get("action"), p.get("data")
        log(a, "comando", topico=m.topic, tipo=tipo, acao=acao, data=data)
        if tipo == "light" and acao == "control":
            estado["luz"] = 1 if data.get("status") else 0
            relatar("light", "control", {"type": 2, "status": estado["luz"], "brightness": 100 if estado["luz"] else 0})
        elif tipo == "light" and acao == "query":
            relatar("light", "query", {"lights": [{"type": 2, "status": estado["luz"], "brightness": 100 if estado["luz"] else 0}]})
        elif tipo == "multiColorBox" and acao == "feedFilament":
            fs = data["multi_color_box"][0]["feed_status"]
            estado["carregada"] = fs["slot_index"] if fs["type"] == 1 else -1
            relatar("multiColorBox", "feedFilament", caixa())
        elif tipo == "multiColorBox" and acao == "getInfo":
            relatar("multiColorBox", "getInfo", caixa())
        elif tipo == "info" and acao == "query":
            relatar("info", "query", {"printerName": "Kobra emulada", "state": "free", "temp": {"curr_nozzle_temp": 25, "curr_hotbed_temp": 24},
                                      "urls": {}, "features": {}})

    c.on_message = chegou
    for _ in range(30):   # o broker leva um instante para abrir a porta
        try:
            c.connect("127.0.0.1", 1884)
            break
        except OSError:
            time.sleep(0.5)
    c.subscribe(f"{PREFIXO}/web/printer/#")
    c.loop_forever()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ip", default="0.0.0.0")
    ap.add_argument("--ip-publico", default="")
    ap.add_argument("--log", default="anycubic-comandos.jsonl")
    a = ap.parse_args()
    ip_publico = a.ip_publico or subprocess.run(["hostname", "-I"], capture_output=True, text=True).stdout.split()[0]
    pasta = tempfile.mkdtemp()
    b = broker(pasta)
    time.sleep(1)
    threading.Thread(target=servidor_http, args=(a, ip_publico), daemon=True).start()
    try:
        impressora(a)
    finally:
        b.terminate()


if __name__ == "__main__":
    main()
