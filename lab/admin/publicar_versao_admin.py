#!/usr/bin/env python3
"""Publica uma versão do Filuna Slicer Admin (item 6 da 2.5.107) para a atualização direta do administrador.

Uso (no servidor, depois do OK do Anderson):
    publicar_versao_admin.py --zip filuna-rapido-windows-exe-<sha>.zip --versao 2.5.107
        [--chave /root/.filuna-correcao/p256.pem] [--destino /var/lib/filuna-v2/slicer-admin] [--so-pacote saida.zip]

O que faz:
  1. Monta o pacote do administrador a partir do artefato portátil da compilação (o conteúdo de build/OrcaSlicer com o
     filuna-build.json): pasta "Filuna Slicer Admin" com o marcador filuna-admin.txt e o ícone filuna-admin.ico na raiz.
     É esse marcador que faz o programa ser o Filuna Slicer Admin (pasta de dados e ícone próprios, botão Admin).
  2. Escreve o documento da versão e assina com ECDSA P-256 (a mesma chave da camada 3; a chave privada só existe no
     servidor). O programa confere a assinatura, o tamanho e o SHA-256 do pacote antes de perguntar se troca.
  3. Grava FilunaSlicerAdmin.zip, versao.sig e versao.txt na pasta que o site entrega em /api/admin/v1/slicer/versao.
A versão nunca desce: uma versão menor ou igual à publicada é recusada.
Com --so-pacote, só monta o pacote (para instalar a primeira vez), sem assinar nem publicar.
"""
import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

PASTA = "Filuna Slicer Admin"
MARCADOR = "filuna-slicer-admin\n"
LIMITE = 1500 * 1024 * 1024


def der_para_rs(der: bytes) -> str:
    """Assinatura do openssl (DER: SEQUENCE{INTEGER r, INTEGER s}) -> R e S de 32 bytes em hexadecimal."""
    i = 2 + (der[1] & 0x7F if der[1] & 0x80 else 0)
    partes = []
    while i < len(der):
        n = der[i + 1]
        partes.append(int.from_bytes(der[i + 2:i + 2 + n], "big"))
        i += 2 + n
    return partes[0].to_bytes(32, "big").hex() + partes[1].to_bytes(32, "big").hex()


def versao_tupla(v: str) -> tuple:
    if not re.fullmatch(r"\d+(\.\d+){1,3}", v or ""):
        raise SystemExit(f"RECUSADO: versão inválida: {v!r}")
    return tuple(int(x) for x in v.split("."))


def montar_pacote(artefato: Path, saida: Path) -> str:
    """Devolve o id da compilação (filuna-build.json)."""
    with zipfile.ZipFile(artefato) as z:
        nomes = [n for n in z.namelist() if not n.endswith("/")]
        for n in nomes:
            if n.startswith("/") or ".." in Path(n).parts or "\\" in n:
                raise SystemExit(f"RECUSADO: caminho estranho no artefato: {n}")
        # o artefato pode vir com uma pasta por fora: a raiz é onde está o filuna-build.json
        raiz = min((n[: -len("filuna-build.json")] for n in nomes if n.endswith("filuna-build.json")), key=len, default=None)
        if raiz is None:
            raise SystemExit("RECUSADO: o artefato não tem filuna-build.json (não é a compilação portátil)")
        build = str(json.loads(z.read(raiz + "filuna-build.json")).get("build") or "")
        if not re.fullmatch(r"[0-9A-Za-z._-]{1,40}", build):
            raise SystemExit(f"RECUSADO: id de compilação inválido: {build!r}")
        tem = set(nomes)
        for obrig in (raiz + "OrcaSlicer.dll",):
            if obrig not in tem:
                raise SystemExit(f"RECUSADO: o artefato não tem {obrig}")
        exe = next((n for n in nomes if n.startswith(raiz) and "/" not in n[len(raiz):] and n.lower().endswith(".exe") and "filuna" in n.lower()), None)
        if exe is None:
            raise SystemExit("RECUSADO: o artefato não tem o executável do Filuna")
        ico = raiz + "resources/images/filuna-admin.ico"
        if ico not in tem:
            raise SystemExit("RECUSADO: esta compilação não tem o ícone do Admin (compilação anterior ao item 6?)")
        tmp = saida.with_name(saida.name + ".tmp")
        with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as o:
            for n in sorted(nomes):
                if not n.startswith(raiz) or n[len(raiz):] in ("filuna-admin.txt", "filuna-admin.ico"):
                    continue
                rel = n[len(raiz):]
                if rel.startswith("data_dir/"):
                    continue  # o Admin guarda os dados em %APPDATA%\FilunaAdmin, nunca na pasta do programa
                info = zipfile.ZipInfo(f"{PASTA}/{rel}", date_time=(2026, 1, 1, 0, 0, 0))
                info.compress_type = zipfile.ZIP_DEFLATED
                info.external_attr = 0o644 << 16
                with z.open(n) as f, o.open(info, "w") as g:
                    while True:
                        b = f.read(1 << 20)
                        if not b:
                            break
                        g.write(b)
            o.writestr(zipfile.ZipInfo(f"{PASTA}/filuna-admin.txt", date_time=(2026, 1, 1, 0, 0, 0)), MARCADOR)
            o.writestr(zipfile.ZipInfo(f"{PASTA}/filuna-admin.ico", date_time=(2026, 1, 1, 0, 0, 0)), z.read(ico))
        os.replace(tmp, saida)
    return build


def sha256(p: Path) -> str:
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--zip", required=True, type=Path, help="artefato filuna-rapido-windows-exe-<sha>.zip")
    ap.add_argument("--versao", help="versão (ex.: 2.5.107); obrigatória para publicar")
    ap.add_argument("--chave", type=Path, default=Path("/root/.filuna-correcao/p256.pem"))
    ap.add_argument("--destino", type=Path, default=Path(os.environ.get("FILUNA_SLICER_ADMIN_DIR", "/var/lib/filuna-v2/slicer-admin")))
    ap.add_argument("--so-pacote", type=Path, help="só monta o pacote neste arquivo (primeira instalação)")
    ns = ap.parse_args(argv)

    if ns.so_pacote:
        build = montar_pacote(ns.zip, ns.so_pacote)
        print(f"Pacote do Filuna Slicer Admin montado: {ns.so_pacote} (compilação {build}, {ns.so_pacote.stat().st_size} bytes)")
        return 0

    nova = versao_tupla(ns.versao)
    if not ns.chave.exists():
        raise SystemExit(f"RECUSADO: chave de assinatura não encontrada: {ns.chave}")
    ns.destino.mkdir(parents=True, exist_ok=True)
    atual = ns.destino / "versao.txt"
    if atual.exists():
        m = re.search(r"^versao=(.+)$", atual.read_text(encoding="ascii"), re.M)
        if m and versao_tupla(m.group(1).strip()) >= nova:
            raise SystemExit(f"RECUSADO: a versão publicada ({m.group(1).strip()}) já é igual ou maior que {ns.versao}; nunca voltar versão")

    with tempfile.TemporaryDirectory(dir=ns.destino) as tmp:
        pacote = Path(tmp) / "FilunaSlicerAdmin.zip"
        build = montar_pacote(ns.zip, pacote)
        tamanho = pacote.stat().st_size
        if tamanho > LIMITE:
            raise SystemExit("RECUSADO: pacote maior que o limite do programa (1,5 GB)")
        doc = f"filuna-admin-versao-1\nversao={ns.versao}\nbuild={build}\nzip_sha256={sha256(pacote)}\ntamanho={tamanho}\n"
        doc_arq = Path(tmp) / "versao.txt"
        doc_arq.write_text(doc, encoding="ascii", newline="\n")
        der = subprocess.run(["openssl", "dgst", "-sha256", "-sign", str(ns.chave), str(doc_arq)], capture_output=True, check=True).stdout
        assinatura = der_para_rs(der)
        # confere a assinatura com a chave pública antes de publicar
        pub = subprocess.run(["openssl", "pkey", "-in", str(ns.chave), "-pubout"], capture_output=True, check=True).stdout
        (Path(tmp) / "pub.pem").write_bytes(pub)
        (Path(tmp) / "sig.der").write_bytes(der)
        ok = subprocess.run(["openssl", "dgst", "-sha256", "-verify", str(Path(tmp) / "pub.pem"), "-signature", str(Path(tmp) / "sig.der"), str(doc_arq)],
                            capture_output=True)
        if ok.returncode != 0:
            raise SystemExit("RECUSADO: a assinatura não conferiu")
        (Path(tmp) / "versao.sig").write_text(assinatura + "\n", encoding="ascii")
        # ordem: pacote, assinatura, documento. No meio da troca o programa vê assinatura ou SHA diferente e recusa.
        os.replace(pacote, ns.destino / "FilunaSlicerAdmin.zip")
        os.replace(Path(tmp) / "versao.sig", ns.destino / "versao.sig")
        os.replace(doc_arq, ns.destino / "versao.txt")
    print(f"Publicado Filuna Slicer Admin {ns.versao} (compilação {build}, {tamanho} bytes) em {ns.destino}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
