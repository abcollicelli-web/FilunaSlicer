"""Filuna — amostras da parte de TESTE da IA da câmera (mesma montagem e mesma separação do treino), reduzidas a 224x224,
para validar no servidor de teste a mesma conta que o Filuna Slicer faz. Base: treino da IA da câmera (ok, espaguete, peça solta, empenamento) no Kaggle, com dados de licença
comercial: nimbus200/3d-printing-errors (Apache-2.0, Nils Beyer) e chekhov1337/3d-printing-defects-binary-classification-dataset (MIT)."""
import csv, glob, os, re, random, shutil, subprocess, sys, collections
subprocess.run([sys.executable, "-m", "pip", "install", "-q", "onnxruntime"], check=False)
W = "/kaggle/working"
base = os.path.dirname(glob.glob("/kaggle/input/**/treinar.py", recursive=True)[0])
os.makedirs(f"{W}/lab/camera_ia", exist_ok=True); os.makedirs(f"{W}/resources/web/filuna/ia", exist_ok=True)
shutil.copy(f"{base}/treinar.py", f"{W}/lab/camera_ia/treinar.py")
shutil.copy(f"{base}/mobilenetv2-caracteristicas.onnx", f"{W}/resources/web/filuna/ia/mobilenetv2-caracteristicas.onnx")
dados = "/tmp/dados"
r = random.Random(7)
por = collections.defaultdict(list)
# nimbus: 0 GOOD, 4 SPAGHETTI (1 e 2 ficam de fora: não param a impressão)
csvs = glob.glob("/kaggle/input/**/all_images_no_filter.csv", recursive=True)
imgs = {os.path.basename(p): p for p in glob.glob("/kaggle/input/**/Printing_Errors/images/**/*.png", recursive=True)}
print("nimbus imagens", len(imgs))
for linha in csv.DictReader(open(csvs[0]), delimiter=";"):
    p = imgs.get(linha["image"])
    if p and linha["class"] in ("0", "4"):
        por["ok" if linha["class"] == "0" else "espaguete"].append(p)
# chekhov: o nome do arquivo diz o defeito
cont = collections.Counter()
for p in glob.glob("/kaggle/input/**/timelapse/**/*.jpg", recursive=True):
    n = os.path.basename(p).lower(); tipo = re.sub(r"_\d+\.jpg$", "", n).split("_", 2)[-1]; cont[tipo] += 1
    if tipo in ("bad_adhesion", "adh") or "detach" in n: por["peca_solta"].append(p)
    elif "warp" in n: por["empenamento"].append(p)
    elif "spaghetti" in n: por["espaguete"].append(p)
    elif tipo == "ok": por["ok_chekhov"].append(p)   # quadro bom da mesma câmera das falhas: evita o atalho "câmera = defeito"
print("chekhov tipos", cont.most_common(20))
r.shuffle(por["ok"]); r.shuffle(por["ok_chekhov"])
por["ok"] = por["ok"][:1500] + por.pop("ok_chekhov")[:1500]   # bons das duas fontes, em partes iguais
for c, lista in por.items():
    r.shuffle(lista)
    lista[:] = lista[:3000]
    os.makedirs(f"{dados}/{c}", exist_ok=True)
    for i, p in enumerate(lista):
        os.symlink(p, f"{dados}/{c}/{i}{os.path.splitext(p)[1]}")
    print(c, len(lista))

sys.path.insert(0, f"{W}/lab/camera_ia")
import treinar as T
from PIL import Image
itens = [(p, c, "kaggle") for p, c in T.ler_pastas(__import__("pathlib").Path(dados))]
cont = {c: sum(1 for _, x, _ in itens if x == c) for c in T.CLASSES}
classes = ["ok"] + [c for c in T.CLASSES[1:] if cont[c] >= 20]
random.Random(7).shuffle(itens)
itens = [i for i in itens if i[1] in classes]
teste = itens[int(len(itens) * 0.8):]
print("teste", len(teste), collections.Counter(c for _, c, _ in teste))
rr = random.Random(11)
os.makedirs(f"{W}/amostras", exist_ok=True)
por = collections.defaultdict(list)
for p, c, _ in teste:
    por[c].append(p)
for c, lista in por.items():
    rr.shuffle(lista)
    for i, p in enumerate(lista[:60]):
        Image.open(p).convert("RGB").resize((224, 224), Image.BILINEAR).save(f"{W}/amostras/{c}-{i:02d}.png")
shutil.make_archive(f"{W}/amostras-teste", "zip", f"{W}/amostras")
shutil.rmtree(f"{W}/amostras", ignore_errors=True); shutil.rmtree(f"{W}/lab", ignore_errors=True); shutil.rmtree(f"{W}/resources", ignore_errors=True)
print("ok")
