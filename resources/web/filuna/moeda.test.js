// Confere a formatação de dinheiro das telas Filuna (ponte.js e farm-plano.js) em real e em dólar (iguais ao de sempre) e
// nas 20 moedas da expansão (§3.10), uma por país. Rodar: node resources/web/filuna/moeda.test.js
// Os textos esperados das moedas novas são a saída real do Intl.NumberFormat do Node 22 (ICU 78) deste ambiente: o Intl
// usa espaço inseparável (\u00a0) entre o símbolo e o número; es-ES e pt-PT só agrupam milhar a partir de 5 dígitos.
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
vm.runInContext(fs.readFileSync(base + "farm-plano.js", "utf8"), ctx);
const F = ctx.Filuna, FP = ctx.FarmPlano;
// Brasil (sem moeda conhecida): igual ao de antes
assert.strictEqual(F.moeda(), "BRL");
assert.strictEqual(F.reais(1234.5), "R$ 1234,50");
assert.strictEqual(F.simbolo(), "R$");
assert.strictEqual(F.valorCampo(12.5), "12,50");
assert.strictEqual(F.lerValor("12,50"), 12.5);
[["1.234,50", 1234.5], ["1.000,00", 1000], ["1.500", 1500], ["25.50", 25.5], ["R$ 2.350,00", 2350]].forEach(function (c) { assert.strictEqual(F.lerValor(c[0]), c[1], c[0]); });
assert.strictEqual(FP.reais(1234.5), "R$ 1.234,50");
// conta dos EUA: o site manda "moeda": "USD" em /resumo e a ponte guarda
ctx.fetch = () => Promise.resolve({ ok: true, json: () => Promise.resolve({ moeda: "USD", conta: {} }) });
(async () => {
	ctx.wx = { postMessage(m) { const p = JSON.parse(m); setImmediate(() => F._resposta(p.id, true, p.acao == "config.ler" ? { valor: "tok" } : {})); } };
	await F.iniciar();
	await F.api("GET", "/resumo");
	assert.strictEqual(F.moeda(), "USD");
	assert.strictEqual(F.reais(1234.5), "$1,234.50");
	assert.strictEqual(F.reais(-3), "-$3.00");
	assert.strictEqual(F.simbolo(), "$");
	assert.strictEqual(F.valorCampo(12.5), "12.50");
	assert.strictEqual(F.lerValor("1,234.56"), 1234.56);
	assert.strictEqual(F.lerValor("$12.50"), 12.5);
	assert.strictEqual(F.lerValor("12,50"), 12.5);
	assert.strictEqual(F.lerValor(""), null);
	assert.strictEqual(FP.reais(1234.5), "$1,234.50");
	console.log("ok: real igual ao de antes; dólar $1,234.50");
	await moedasNovas();
})().catch(e => { console.error(e); process.exit(1); });

// [país, moeda, 1234.5, 12.5, símbolo]
const NOVAS = [
	["PT", "EUR", "1234,50\u00a0\u20ac", "12,50\u00a0\u20ac", "\u20ac"],
	["ES", "EUR", "1234,50\u00a0\u20ac", "12,50\u00a0\u20ac", "\u20ac"],
	["AR", "ARS", "$\u00a01.234,50", "$\u00a012,50", "$"],
	["BO", "BOB", "Bs\u00a01.234,50", "Bs\u00a012,50", "Bs"],
	["CL", "CLP", "$1.235", "$13", "$"],
	["CO", "COP", "$\u00a01.235", "$\u00a013", "$"],
	["EC", "USD", "$1.234,50", "$12,50", "$"],
	["PY", "PYG", "Gs.\u00a01.235", "Gs.\u00a013", "Gs."],
	["PE", "PEN", "S/\u00a01,234.50", "S/\u00a012.50", "S/"],
	["UY", "UYU", "$\u00a01.234,50", "$\u00a012,50", "$"],
	["VE", "VES", "Bs.S\u00a01.234,50", "Bs.S\u00a012,50", "Bs.S"],
	["CA", "CAD", "$1,234.50", "$12.50", "$"],
	["GY", "GYD", "$1,234.50", "$12.50", "$"],
	["SR", "SRD", "$\u00a01.234,50", "$\u00a012,50", "$"],
	["AO", "AOA", "1\u00a0234,50\u00a0Kz", "12,50\u00a0Kz", "Kz"],
	["MZ", "MZN", "1234,50\u00a0MTn", "12,50\u00a0MTn", "MTn"],
	["CV", "CVE", "1234,50\u00a0CVE", "12,50\u00a0CVE", "CVE"],
	["GW", "XOF", "1235\u00a0F\u202fCFA", "13\u00a0F\u202fCFA", "F\u202fCFA"],
	["ST", "STN", "1234,50\u00a0Db", "12,50\u00a0Db", "Db"],
	["TL", "USD", "1234,50\u00a0US$", "12,50\u00a0US$", "US$"],
	["GQ", "XAF", "FCFA\u00a01235", "FCFA\u00a013", "FCFA"],
];

// Cada país num contexto novo: o programa diz o país (filuna_pais) e a moeda (filuna_moeda), sem cópia local.
async function umPais(pais, moeda, locais) {
	const c = Object.assign({}, ctx, { FILUNA_LOCAL: locais ? { pais: pais, regiao_windows: "es-es", fuso_windows: "Romance Standard Time" } : undefined });
	c.globalThis = c; c.window = c;
	c.wx = { postMessage(m) {
		const p = JSON.parse(m);
		const r = p.acao == "config.ler" ? { valor: p.dados.chave == "filuna_moeda" ? moeda : p.dados.chave == "filuna_pais" ? pais : "" } : {};
		setImmediate(() => c.Filuna._resposta(p.id, true, r));
	} };
	vm.createContext(c);
	vm.runInContext(fs.readFileSync(base + "ponte.js", "utf8") + "\nthis.Filuna = Filuna;", c);
	vm.runInContext(fs.readFileSync(base + "farm-plano.js", "utf8"), c);
	await c.Filuna.iniciar();
	return c;
}

async function moedasNovas() {
	let n = 0;
	for (const [pais, moeda, grande, pequeno, simb] of NOVAS) {
		const c = await umPais(pais, moeda);
		const F = c.Filuna, FP = c.FarmPlano;
		assert.strictEqual(F.moeda(), moeda, pais);
		assert.strictEqual(F.pais(), pais, pais);
		assert.strictEqual(F.reais(1234.5), grande, pais);
		assert.strictEqual(F.reais(12.5), pequeno, pais);
		assert.strictEqual(FP.reais(1234.5), grande, pais + " (Farm)");
		assert.strictEqual(F.simbolo(), simb, pais);
		assert.strictEqual(F.formatarMoeda(1234.5, moeda, pais), grande, pais);
		// campo de texto e leitura de volta no formato do país
		const semCentavos = ["CLP", "COP", "PYG", "XOF", "XAF"].indexOf(moeda) >= 0;
		const ponto = ["PE", "CA", "GY"].indexOf(pais) >= 0;
		assert.strictEqual(F.valorCampo(12.5), semCentavos ? "13" : ponto ? "12.50" : "12,50", pais);
		assert.strictEqual(F.lerValor(F.valorCampo(1234.5)), semCentavos ? 1235 : 1234.5, pais);
		assert.strictEqual(F.lerValor(semCentavos ? "1.500" : ponto ? "1,234.56" : "1.234,56"), semCentavos ? 1500 : 1234.56, pais);
		if (!semCentavos) assert.strictEqual(F.lerValor(ponto ? "12,50" : "12.50"), 12.5, pais + " separador trocado");
		assert.strictEqual(F.lerValor(""), null, pais);
		assert.ok(F.precoExemploKg() > 0, pais);
		n++;
	}
	// moeda sem país conhecido: formato do primeiro país que usa a moeda; moeda inválida guardada é ignorada (real)
	const semPais = await umPais("", "EUR");
	assert.strictEqual(semPais.Filuna.reais(1234.5), "1234,50\u00a0\u20ac");
	const invalida = await umPais("", "MXN");
	assert.strictEqual(invalida.Filuna.moeda(), "BRL");
	assert.strictEqual(invalida.Filuna.reais(1234.5), "R$ 1234,50");
	// país escolhido + região e fuso do Windows vão no login como campos novos
	const comLocal = await umPais("ES", "EUR", true);
	assert.deepStrictEqual(Object.assign({}, comLocal.Filuna.dadosDoLocal()), { pais: "ES", regiao_windows: "es-es", fuso_windows: "Romance Standard Time" });
	assert.strictEqual(comLocal.Filuna.paises().length, 31); // 2.5.116: Itália e outros países novos na tela de país
	assert.strictEqual(comLocal.Filuna.moedas().length, 20);
	console.log("ok: " + n + " países com moeda nova (formato do Intl do Node " + process.versions.node + ", ICU " + process.versions.icu + ")");
}
