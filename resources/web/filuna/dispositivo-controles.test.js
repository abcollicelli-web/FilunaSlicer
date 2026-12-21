// Confere as regras puras do cartão da impressora (dispositivo-controles.js), iguais às da 2.5.119, e a linha
// "Não existe nesta impressora" da chave motor_unico (E1). Rodar: node resources/web/filuna/dispositivo-controles.test.js
// Plano FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md, etapas E0.5 e E1.
const fs = require("fs"), vm = require("vm"), assert = require("assert");
const ctx = { console };
ctx.window = ctx;
vm.createContext(ctx);
vm.runInContext(fs.readFileSync(__dirname + "/dispositivo-controles.js", "utf8"), ctx);
const D = ctx.DispositivoControles;
let n = 0;
const ok = (c, m) => { assert.ok(c, m); n++; };
const igual = (a, b, m) => { assert.deepStrictEqual(JSON.parse(JSON.stringify(a)), b, m); n++; };

// tem: só na impressora ativa e só o que está na lista
const v = { controles: ["bico", "mesa"] };
ok(D.tem(v, true, "bico"), "bico existe na ativa");
ok(!D.tem(v, true, "luz"), "luz fora da lista");
ok(!D.tem(v, false, "bico"), "fora da ativa: falso");
ok(!D.tem({}, true, "bico"), "sem lista: falso");

// câmera: FLV pelo mpegts (Anycubic) e repasse (o endereço /flv não vira imagem)
igual(D.tocadorDaCamera({ camera_url: "http://10.0.0.5:18088/flv", camera_flv: "http://127.0.0.1:1/cam?u=x" }, true, true),
	{ flv: "http://127.0.0.1:1/cam?u=x", camVivo: "" }, "FLV com mpegts");
igual(D.tocadorDaCamera({ camera_url: "http://10.0.0.5:18088/flv", camera_flv: "http://127.0.0.1:1/cam?u=x" }, true, false),
	{ flv: "", camVivo: "" }, "FLV sem mpegts: nada a tocar");
// a falha de hoje, fotografada: /live/... sem camera_flv vira imagem pelo repasse (etapa E5 resolve o tipo do vídeo)
igual(D.tocadorDaCamera({ camera_url: "http://10.0.0.5:8080/live/abc", camera_repasse: "http://127.0.0.1:2/r" }, true, true),
	{ flv: "", camVivo: "http://127.0.0.1:2/r" }, "live sem flv usa o repasse");
igual(D.tocadorDaCamera({ camera_url: "http://10.0.0.5:8080/live/abc" }, true, true),
	{ flv: "", camVivo: "http://10.0.0.5:8080/live/abc" }, "sem repasse usa o endereço");
igual(D.tocadorDaCamera({ camera_url: "http://10.0.0.5:8080/live/abc", camera_flv: "http://127.0.0.1:1/f" }, false, true),
	{ flv: "", camVivo: "" }, "fora da ativa: sem câmera");

// texto depois do controle
assert.strictEqual(D.textoDepoisDoControle({ ok: true }), "Comando enviado para a impressora."); n++;
assert.strictEqual(D.textoDepoisDoControle({ erro: "Este controle não existe nesta impressora.", nao_existe: true }), "Este controle não existe nesta impressora."); n++;
assert.strictEqual(D.textoDepoisDoControle(null), "Comando enviado para a impressora."); n++;

// E1: linha "Não existe nesta impressora"
assert.strictEqual(D.linhaNaoExiste({ controles_nao_existem: ["bico", "mesa"] }), "Não existe nesta impressora: aquecer o bico, aquecer a mesa."); n++;
assert.strictEqual(D.linhaNaoExiste({ controles_nao_existem: [] }), ""); n++;
assert.strictEqual(D.linhaNaoExiste({}), ""); n++;
assert.strictEqual(D.linhaNaoExiste(null), ""); n++;
// os 11 controles de TODOS (Utils/FilunaControles.hpp) têm nome
const TODOS = ["bico", "mesa", "home", "mover", "luz", "ventilador", "ventilador_aux", "ventilador_caixa", "velocidade", "carregar", "descarregar"];
igual(Object.keys(D.NOMES), TODOS, "NOMES na ordem de TODOS");
assert.strictEqual(D.linhaNaoExiste({ controles_nao_existem: TODOS }),
	"Não existe nesta impressora: aquecer o bico, aquecer a mesa, zerar os eixos, mover os eixos, luz, ventilador da peça, " +
	"ventilador auxiliar, ventilador da câmara, velocidade, carregar filamento, descarregar filamento."); n++;

// a tela usa o arquivo (e não uma cópia das regras)
const html = fs.readFileSync(__dirname + "/dispositivo.html", "utf8");
ok(html.indexOf('<script src="dispositivo-controles.js"></script>') >= 0, "dispositivo.html carrega o arquivo");
for (const f of ["tem(v, ativa, k)", "tocadorDaCamera(", "textoDepoisDoControle(r)", "linhaNaoExiste(v)"])
	ok(html.indexOf("DispositivoControles." + f) >= 0, "dispositivo.html usa " + f);
ok(html.indexOf("mpegts.isSupported() ? v.camera_flv") < 0, "regra da câmera só no arquivo");

console.log(n + " conferências, tudo certo");
