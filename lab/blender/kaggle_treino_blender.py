"""Filuna IA — treino no Kaggle: modelo do Google (Gemma 3, 1B instruções) aprende a transformar o pedido do cliente
nos comandos fixos do módulo Blender do Filuna (resources/filuna/blender/filuna_blender.py).

Entradas (fontes do kernel):
  - dataset andersonbarroso/filuna-blender-pares: pares.jsonl (gerar_pares.py) e filuna_blender.py (para validar)
  - modelo google/gemma-3 / transformers / gemma-3-1b-it (o dono aceita os termos do Gemma no Kaggle uma vez)
Saída em /kaggle/working: adaptador LoRA, relatorio.json (acertos no conjunto separado, antes e depois do treino).

Acerto = a resposta é um JSON que passa no validar() do roteiro do Blender e tem as mesmas operações do esperado.
"""
import glob
import json
import os
import random
import sys
import time

import subprocess
subprocess.run([sys.executable, "-m", "pip", "install", "-q", "peft"], check=False)   # só o peft: o resto já vem no Kaggle
# rodada 3 parou aqui: o Kaggle traz torchao 0.10 e o peft novo só aceita acima de 0.16 (ImportError ao criar o LoRA).
# O treino não usa torchao: tirar o pacote faz o peft seguir sem ele.
subprocess.run([sys.executable, "-m", "pip", "uninstall", "-y", "-q", "torchao"], check=False)

import torch
from peft import LoraConfig, get_peft_model
from transformers import AutoModelForCausalLM, AutoTokenizer, Trainer, TrainingArguments

T0 = time.time()
ENT = "/kaggle/input"
SAIDA = "/kaggle/working"
pares_arq = glob.glob(f"{ENT}/**/pares.jsonl", recursive=True)[0]
sys.path.insert(0, os.path.dirname(glob.glob(f"{ENT}/**/filuna_blender.py", recursive=True)[0]))
import filuna_blender  # noqa: E402

modelo_dir = [d for d in glob.glob(f"{ENT}/**/config.json", recursive=True) if "gemma" in d.lower()]
if not modelo_dir:
    raise SystemExit("Gemma não encontrado nas entradas: aceite os termos do Gemma no Kaggle e adicione o modelo ao kernel.")
MODELO = os.path.dirname(modelo_dir[0])

SISTEMA = ("Você é a Filuna. Transforme o pedido do cliente em comandos do módulo Blender do Filuna. Responda só com JSON "
           "{\"comandos\": [...]} usando apenas: cubo, cilindro, esfera, cone, toro, texto, mover, girar, escalar, booleana, "
           "chanfro, suavizar, matriz, casca, apagar. Medidas em mm.")

pares = [json.loads(l) for l in open(pares_arq, encoding="utf-8")]
random.Random(42).shuffle(pares)
teste, treino = pares[:200], pares[200:]


def conversa(p, com_resposta=True):
    m = [{"role": "user", "content": SISTEMA + "\n\nPedido: " + p["pedido"]}]
    if com_resposta:
        m.append({"role": "assistant", "content": json.dumps({"comandos": p["comandos"]}, ensure_ascii=False)})
    return m


tok = AutoTokenizer.from_pretrained(MODELO)
modelo = AutoModelForCausalLM.from_pretrained(MODELO, torch_dtype=torch.bfloat16 if torch.cuda.is_bf16_supported() else torch.float16,
                                              device_map="auto", attn_implementation="eager")


def so_ids(x):
    # transformers novo devolve BatchEncoding (dicionário) no apply_chat_template; o antigo, a lista/tensor
    return x["input_ids"] if hasattr(x, "keys") else x


def avaliar(n=200):
    ok, validos = 0, 0
    modelo.eval()
    for p in teste[:n]:
        ids = so_ids(tok.apply_chat_template(conversa(p, False), add_generation_prompt=True, return_tensors="pt")).to(modelo.device)
        with torch.no_grad():
            out = modelo.generate(ids, max_new_tokens=700, do_sample=False)
        txt = tok.decode(out[0][ids.shape[1]:], skip_special_tokens=True).strip().strip("`").removeprefix("json").strip()
        try:
            cmds = filuna_blender.validar(json.loads(txt))
            validos += 1
            ok += [c["op"] for c in cmds] == [c["op"] for c in p["comandos"]]
        except Exception:
            pass
    return {"json_valido": validos / n, "mesmas_operacoes": ok / n}


antes = avaliar(50)
print("antes", antes, flush=True)


class Pares(torch.utils.data.Dataset):
    """Conversa inteira tokenizada; a perda conta só a resposta (os comandos), não o pedido."""
    def __init__(self, lista):
        self.itens = []
        for p in lista:
            pre = list(so_ids(tok.apply_chat_template(conversa(p, False), add_generation_prompt=True, tokenize=True)))
            tudo = list(so_ids(tok.apply_chat_template(conversa(p), tokenize=True)))[:1024]
            rot = [-100] * min(len(pre), len(tudo)) + tudo[len(pre):]
            self.itens.append((tudo, rot[:len(tudo)]))
    def __len__(self):
        return len(self.itens)
    def __getitem__(self, i):
        return self.itens[i]


def juntar(lote):
    n = max(len(a) for a, _ in lote)
    pad = tok.pad_token_id if tok.pad_token_id is not None else 0
    ids = torch.tensor([a + [pad] * (n - len(a)) for a, _ in lote])
    rot = torch.tensor([b + [-100] * (n - len(b)) for _, b in lote])
    return {"input_ids": ids, "attention_mask": (ids != pad).long() | (rot != -100).long(), "labels": rot}


modelo.gradient_checkpointing_enable()
modelo.enable_input_require_grads()
modelo = get_peft_model(modelo, LoraConfig(r=16, lora_alpha=32, lora_dropout=0.05, target_modules="all-linear", task_type="CAUSAL_LM"))
args = TrainingArguments(output_dir=f"{SAIDA}/treino", num_train_epochs=2, per_device_train_batch_size=4, gradient_accumulation_steps=4,
                         learning_rate=2e-4, logging_steps=25, save_strategy="no", report_to=[], remove_unused_columns=False,
                         fp16=not torch.cuda.is_bf16_supported(), bf16=torch.cuda.is_bf16_supported())
Trainer(model=modelo, args=args, train_dataset=Pares(treino), data_collator=juntar).train()
depois = avaliar(200)
print("depois", depois, flush=True)
modelo.save_pretrained(f"{SAIDA}/filuna-blender-lora")
json.dump({"modelo_base": "google/gemma-3-1b-it", "pares_treino": len(treino), "pares_teste": len(teste), "antes_50": antes,
           "depois_200": depois, "minutos": round((time.time() - T0) / 60, 1)}, open(f"{SAIDA}/relatorio.json", "w"), indent=1)
