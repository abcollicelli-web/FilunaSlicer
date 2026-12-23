// 2.5.122: a mesma bobina tem um número só nas telas do programa, o da etiqueta ("B-0003"). O site conta por cor ("Preto
// nº 1"); a ponte troca pelo da etiqueta (Filuna.numerarBobinas). Mesa, pedido e bobina que só existe no site não mudam.
// Rodar: node resources/web/filuna/numero-bobina.test.js
const fs = require("fs"), vm = require("vm"), assert = require("assert");
const base = __dirname + "/";
const ouv = {};
const ctx = {
	console, setTimeout: () => 0, setInterval: () => 0, location: { pathname: "/x.html", reload() {} }, navigator: { userAgent: "t" },
	localStorage: { getItem: () => null, setItem() {}, removeItem() {} },
	document: { addEventListener() {}, getElementById: () => null, createElement: () => ({ style: {} }), body: { appendChild() {} },
		documentElement: { style: { setProperty() {} } } },
	addEventListener() {}, wx: { postMessage() { throw new Error("fora"); } }, FILUNA_IDIOMA: "pt",  // português: o tradutor não carrega
	fetch: () => Promise.reject(new Error("sem rede")), Promise, JSON, Math, Number, String, isFinite, parseFloat,
};
ctx.globalThis = ctx;
ctx.window = ctx;   // no navegador a janela é o objeto global
vm.createContext(ctx);
vm.runInContext(fs.readFileSync(base + "ponte.js", "utf8") + "\nthis.Filuna = Filuna;", ctx);
const F = ctx.Filuna;
const d = {bobinas:[{id:'a',numero:1,material:'PLA',cor_nome:'Preto',restante_g:90},{id:'b',numero:1,material:'PLA',cor_nome:'Verde'},{id:'site',numero:2,material:'PLA',cor_nome:'Verde'}],
imps:[{numero:5,slots:[{bobina_id:'a',bobina_numero:1,posicao:1},{bobina_id:null,bobina_numero:null}],trabalho:{numero:3,total:7,bobina_id:'a'}}],
movimentos:[{bobina_id:'b',numero:1}],pedidos:[{numero:44}],
avisos:[{tipo:'filamento',texto:'K2 precisa de 100 g de PLA Preto e a bobina nº 1 tem 90 g livres para isso. pedido #1 · mesa 1 de 7.',trabalho:{bobina_id:'a',bobina_numero:1,numero:1,total:7}},{tipo:'estoque_baixo',titulo:'Bobina acabando: PLA Preto nº 1',texto:'x'},{tipo:'estoque_baixo',titulo:'Bobina acabando: PLA Verde nº 2',texto:'x'}]};
F.numerarBobinas(d,[{id:'a',codigo:'B-0003'},{id:'b',codigo:'B-0007'}]);
assert.deepStrictEqual(d.bobinas.map(x=>x.numero),['B-0003','B-0007',2]);
assert.strictEqual(d.imps[0].slots[0].bobina_numero,'B-0003');assert.strictEqual(d.imps[0].numero,5);assert.strictEqual(d.imps[0].trabalho.numero,3);assert.strictEqual(d.pedidos[0].numero,44);
assert.strictEqual(d.movimentos[0].numero,'B-0007');assert(d.avisos[0].texto.includes('bobina nº B-0003 tem')&&d.avisos[0].texto.includes('mesa 1 de 7'));
assert.strictEqual(d.avisos[1].titulo,'Bobina acabando: PLA Preto nº B-0003');assert.strictEqual(d.avisos[2].titulo,'Bobina acabando: PLA Verde nº 2');
assert.strictEqual(F.numerarBobinas(null,[]),null);
// pedido já guardado no site: os textos do plano chegam prontos
const pl = { bobinas: [{ id: "a", numero: 1 }, { id: "b", numero: 2 }], plano: { mesas: [{ numero: 1, bloqueio: "filamento", bobina_id: "a" }],
	correcoes: [{ porque: "Vaso (v.stl) precisa de 100 g e a bobina nº 1 tem 90 g. Acabaria na mesa 1.", como: "troque pela bobina nº 2 (700 g) antes de começar", acao: { bobina_id: "b" } },
		{ porque: "x", como: "coloque a bobina PLA Verde nº 2 (700 g) na K2, no lugar da posição 1.", acao: { bobina_id: "b" } }],
	sugestoes: [{ texto: "a K2 está livre. Colocando PLA Verde (bobina nº 2) nela, o prazo cai.", acao: { bobina_id: "b" } }] } };
F.numerarBobinas(pl, [{ id: "a", codigo: "B-0003" }, { id: "b", codigo: "B-0007" }]);
assert(pl.plano.correcoes[0].porque.includes("a bobina nº B-0003 tem 90 g") && pl.plano.correcoes[0].porque.includes("mesa 1"));
assert.strictEqual(pl.plano.correcoes[0].como, "troque pela bobina nº B-0007 (700 g) antes de começar");
assert.strictEqual(pl.plano.correcoes[1].como, "coloque a bobina PLA Verde nº B-0007 (700 g) na K2, no lugar da posição 1.");
assert(pl.plano.sugestoes[0].texto.includes("(bobina nº B-0007) nela"));
console.log("ok: número da bobina (site x etiqueta)");

