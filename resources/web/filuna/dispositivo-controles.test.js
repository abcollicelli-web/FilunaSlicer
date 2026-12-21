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
// os 13 controles de TODOS (Utils/FilunaControles.hpp, 2.5.120: com extrudar e recuar) têm nome; a câmara vem depois
const TODOS = ["bico", "mesa", "home", "mover", "extrudar", "recuar", "luz", "ventilador", "ventilador_aux", "ventilador_caixa", "velocidade", "carregar", "descarregar"];
igual(Object.keys(D.NOMES), TODOS.concat(["camara"]), "NOMES na ordem de TODOS, mais a câmara");
assert.strictEqual(D.linhaNaoExiste({ controles_nao_existem: TODOS }),
	"Não existe nesta impressora: aquecer o bico, aquecer a mesa, zerar os eixos, mover os eixos, extrudar filamento, recuar filamento, luz, ventilador da peça, " +
	"ventilador auxiliar, ventilador da câmara, velocidade, carregar filamento, descarregar filamento."); n++;
// a lista de TODOS é a mesma do C++
const hpp = fs.readFileSync(__dirname + "/../../../src/slic3r/Utils/FilunaControles.hpp", "utf8");
const mTodos = /TODOS\s*=\s*\{([^}]*)\}/.exec(hpp);
ok(mTodos, "TODOS achado no FilunaControles.hpp");
igual(mTodos[1].match(/"([a-z_]+)"/g).map(x => x.slice(1, -1)), TODOS, "TODOS igual ao do C++");

// 2.5.120 (seção 13.3): resposta real
const esp = { ok: true, pedido: "fil1-1", esperando: true, prazo_s: 12, texto: "Pedido enviado — esperando a impressora…" };
ok(D.deveConsultar(esp), "esperando com pedido: consulta");
ok(!D.deveConsultar({ ok: true }), "sem pedido: não consulta (Bambu, chave desligada)");
ok(!D.deveConsultar({ erro: "x" }), "erro: não consulta");
assert.strictEqual(D.textoDepoisDoControle(esp), "Pedido enviado — esperando a impressora…"); n++;
assert.strictEqual(D.textoDepoisDoControle({ ok: true, pedido: "p", esperando: true }), "Pedido enviado — esperando a impressora…"); n++;
assert.strictEqual(D.textoDepoisDoControle({ ok: true, estado: "feito", texto: "Feito." }), "Feito."); n++;
assert.strictEqual(D.textoDoResultado({ estado: "feito", texto: "Feito.", fim: true }), "Feito."); n++;
assert.strictEqual(D.textoDoResultado({ estado: "recusou", texto: "A impressora recusou: Zere os eixos antes (botão Home).", fim: true }),
	"A impressora recusou: Zere os eixos antes (botão Home)."); n++;
assert.strictEqual(D.textoDoResultado({ estado: "recusou", texto: "A impressora recusou: ocupada (código 1009)", fim: true }), "A impressora recusou: ocupada"); n++;
assert.strictEqual(D.textoDoResultado({ estado: "sem_resposta" }), "A impressora não respondeu. Confira na tela dela."); n++;
assert.strictEqual(D.textoDoResultado(null), "A impressora não respondeu. Confira na tela dela."); n++;
assert.strictEqual(D.textoDoResultado({ estado: "enviado" }), "Enviado. A impressora não confirma quando termina."); n++;
for (const e of Object.keys(D.TEXTOS)) ok(!/\d{3,}/.test(D.TEXTOS[e]), "frase sem número: " + e);
assert.strictEqual(D.semCodigo("A impressora não aceitou o comando (-7010)."), "A impressora não aceitou o comando."); n++;
assert.strictEqual(D.semCodigo("Falhou [código 0x0500400E]"), "Falhou"); n++;
assert.strictEqual(D.semCodigo("Zere os eixos antes (botão Home)."), "Zere os eixos antes (botão Home)."); n++;

// confirmação
ok(D.precisaConfirmar("extrudar", 10) && D.precisaConfirmar("recuar", 10), "extrudar e recuar pedem confirmação");
ok(D.precisaConfirmar("camara", 45) && !D.precisaConfirmar("camara", 0), "câmara só ao aquecer");
ok(!D.precisaConfirmar("luz", 1) && !D.precisaConfirmar("bico", 200), "luz e bico não pedem");
assert.strictEqual(D.perguntaConfirmacao("extrudar", 10, "K1C"), "Empurrar 10 mm de filamento pelo bico na K1C? O bico precisa estar quente. Clique de novo para confirmar."); n++;
assert.strictEqual(D.perguntaConfirmacao("camara", 45, ""), "Aquecer a câmara a 45 °C? Clique de novo para confirmar."); n++;

// passos do mover (Bambu com xyz_ctrl: 1 e 10 mm)
igual(D.passosMover({}), [1, 10, 50], "padrão 1/10/50");
igual(D.passosMover({ passos_mover: [1, 10] }), [1, 10], "Bambu xyz_ctrl");

// só durante uma impressão
assert.strictEqual(D.linhaSoImprimindo({ controles_impressao: ["velocidade"] }), "", "sem a chave: frase antiga"); n++;
assert.strictEqual(D.linhaSoImprimindo({ controles_impressao: ["velocidade"], controles_nao_existem: [] }), "", "só velocidade: frase antiga"); n++;
assert.strictEqual(D.linhaSoImprimindo({ controles_impressao: ["ventilador", "velocidade"], controles_nao_existem: [] }),
	"Só durante uma impressão: ventilador da peça, velocidade."); n++;
assert.strictEqual(D.linhaSoImprimindo({ controles_impressao: ["ventilador_caixa"], controles_nao_existem: [] }),
	"Só durante uma impressão: ventilador da câmara."); n++;

// câmera pelo tipo verificado (chave): FLV da Kobra X em /live/ e MJPEG da Flashforge 5M Pro
igual(D.tocadorDaCamera({ camera_url: "http://10.0.0.5:18088/live/abc", camera_repasse: "http://127.0.0.1:2/r", camera_flv: "http://127.0.0.1:2/r", camera_tipo: "flv" }, true, true),
	{ flv: "http://127.0.0.1:2/r", camVivo: "" }, "Kobra X: FLV pelo tipo");
igual(D.tocadorDaCamera({ camera_url: "http://10.0.0.5:18088/live/abc", camera_flv: "http://127.0.0.1:2/r", camera_tipo: "flv" }, true, false),
	{ flv: "", camVivo: "" }, "FLV sem mpegts: nada (não vira imagem quebrada)");
igual(D.tocadorDaCamera({ camera_url: "http://10.0.0.7:8080/?action=stream", camera_repasse: "http://127.0.0.1:2/cam?u=x", camera_tipo: "mjpeg" }, true, true),
	{ flv: "", camVivo: "http://127.0.0.1:2/cam?u=x" }, "5M Pro: imagem MJPEG");
igual(D.tocadorDaCamera({ camera_url: "http://10.0.0.7:8080/?action=stream", camera_tipo: "mjpeg" }, false, true),
	{ flv: "", camVivo: "" }, "fora da ativa: nada");

// a tela usa o arquivo (e não uma cópia das regras)
const html = fs.readFileSync(__dirname + "/dispositivo.html", "utf8");
ok(html.indexOf('<script src="dispositivo-controles.js"></script>') >= 0, "dispositivo.html carrega o arquivo");
for (const f of ["tem(v, ativa, k)", "tocadorDaCamera(", "textoDepoisDoControle(r)", "linhaNaoExiste(v)", "deveConsultar(r)", "textoDoResultado(res)",
	"precisaConfirmar(", "perguntaConfirmacao(", "passosMover(v)", "linhaSoImprimindo(v)"])
	ok(html.indexOf("DispositivoControles." + f) >= 0, "dispositivo.html usa " + f);
ok(html.indexOf("mpegts.isSupported() ? v.camera_flv") < 0, "regra da câmera só no arquivo");
ok(html.indexOf('"dispositivos.resultado"') >= 0, "a tela consulta dispositivos.resultado");
ok(/if \(ativa && v\.ligada && !prep\.adiado/.test(html), "preparação só com a impressora ligada");

console.log(n + " conferências, tudo certo");
