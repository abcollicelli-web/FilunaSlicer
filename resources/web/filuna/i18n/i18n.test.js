// Teste dos dicionários das telas (en.json e es.json) e do tradutor (traduzir.js) em português, espanhol e inglês.
// Roda fora do navegador, sem instalar nada: node resources/web/filuna/i18n/i18n.test.js
// Confere:
//  1. o es.json tem exatamente as mesmas chaves do en.json (nenhuma faltando, nenhuma sobrando, nenhuma vazia);
//  2. cada chave usa os mesmos marcadores {0}, {1}... no inglês e no espanhol (o espanhol pode repetir um marcador,
//     mas não pode perder nem inventar nenhum), e os marcadores %d/%s/%.2f do C++ continuam iguais;
//  3. o traduzir.js funciona nos três idiomas: em português não muda nada; em inglês e espanhol traduz frases,
//     padrões com valores e plurais ("1 bobina ativa", "3 bobinas ativas", "2 correções").
"use strict";
const fs = require("fs");
const path = require("path");
const vm = require("vm");

const pasta = __dirname;
const en = JSON.parse(fs.readFileSync(path.join(pasta, "en.json"), "utf8"));
const es = JSON.parse(fs.readFileSync(path.join(pasta, "es.json"), "utf8"));
const codigo = fs.readFileSync(path.join(pasta, "traduzir.js"), "utf8");
let falhas = 0;

function falhou(msg) {
	falhas++;
	console.log("FALHOU  " + msg);
}

// 1. Mesmas chaves, na mesma ordem, sem tradução vazia.
const SECOES = ["frases", "padroes", "trechos"];
let total = 0;
for (const s of SECOES) {
	const a = Object.keys(en[s] || {}), b = Object.keys(es[s] || {});
	total += b.length;
	const setB = new Set(b), setA = new Set(a);
	const faltam = a.filter((k) => !setB.has(k)), sobram = b.filter((k) => !setA.has(k));
	if (faltam.length) falhou(s + ": " + faltam.length + " chave(s) do en.json faltando no es.json, ex.: " + JSON.stringify(faltam.slice(0, 3)));
	if (sobram.length) falhou(s + ": " + sobram.length + " chave(s) no es.json que não existem no en.json, ex.: " + JSON.stringify(sobram.slice(0, 3)));
	const vazias = b.filter((k) => typeof es[s][k] != "string" || !es[s][k].trim());
	if (vazias.length) falhou(s + ": " + vazias.length + " tradução(ões) vazia(s), ex.: " + JSON.stringify(vazias.slice(0, 3)));
}
for (const s of Object.keys(es)) if (s != "_leia" && !SECOES.includes(s)) falhou("seção desconhecida no es.json: " + s);
if (!falhas) console.log("ok: es.json com as mesmas " + total + " chaves do en.json");

// 2. Marcadores iguais em cada chave.
function marcadores(t) {
	return [...new Set(String(t).match(/\{\d+\}/g) || [])].sort();
}
function formatosC(t) {
	return (String(t).match(/%(\.\d+)?[dsf]/g) || []).sort();
}
let ruins = 0;
for (const s of SECOES)
	for (const k of Object.keys(en[s] || {})) {
		if (!(k in (es[s] || {}))) continue;
		const a = marcadores(en[s][k]).join(" "), b = marcadores(es[s][k]).join(" ");
		if (a != b) { ruins++; falhou(s + " " + JSON.stringify(k) + ": en usa [" + a + "], es usa [" + b + "]"); }
		const c = formatosC(en[s][k]).join(" "), d = formatosC(es[s][k]).join(" ");
		if (c != d) { ruins++; falhou(s + " " + JSON.stringify(k) + ": marcadores do C++ en [" + c + "], es [" + d + "]"); }
	}
if (!ruins) console.log("ok: mesmos marcadores {n} e %d/%s em todas as chaves");

// 3. O tradutor nos três idiomas, cada um num contexto limpo (como uma página nova).
function tradutor(lingua, dic) {
	const ctx = {
		MutationObserver: class { observe() {} },
		NodeFilter: { SHOW_ELEMENT: 1, SHOW_TEXT: 4 },
		document: { documentElement: {}, readyState: "complete", createTreeWalker: () => ({ nextNode: () => null }), addEventListener() {}, body: null },
		location: { protocol: "file:" },
		setTimeout: () => 0,
		FILUNA_IDIOMA: lingua,
		FILUNA_I18N: dic,
	};
	ctx.window = ctx;
	vm.createContext(ctx);
	vm.runInContext(codigo, ctx);
	return ctx.FilunaI18n;
}

const casos = {
	pt: [
		["Salvar", "Salvar"],
		["3 bobinas ativas", "3 bobinas ativas"],
		["Bem-vindo ao Filuna", "Bem-vindo ao Filuna"],
		["R$ 12,90", "R$ 12,90"],
	],
	en: [
		["Salvar", "Save"],
		["1 bobina ativa", "1 active spool"],
		["3 bobinas ativas", "3 active spools"],
		["Etapa 1 de 5 · Peça", "Step 1 of 5 · Part"],
		["Chaveiro do cliente", "Chaveiro do cliente"],
		["R$ 12,90", "R$ 12,90"],
	],
	es: [
		["Salvar", "Guardar"],
		["  Cancelar ", "  Cancelar "],
		["Mesa", "Cama"],
		["Preparação", "Preparar"],
		["Nova versão", "Versión nueva"],
		["1 bobina ativa", "1 bobina activa"],
		["3 bobinas ativas", "3 bobinas activas"],
		["Etapa 1 de 5 · Peça", "Etapa 1 de 5 · Pieza"],
		["Mesa 2 de 4", "Cama 2 de 4"],
		["A impressora A1-ASHLEY está desligada ou fora da rede.", "La impresora A1-ASHLEY está apagada o fuera de la red."],
		["O arquivo tem 3 peças diferentes e 2 cores. O Filuna monta as peças na mesa de cada impressora, com folga entre elas, e divide em mais mesas quando não cabe.",
			"El archivo tiene 3 piezas diferentes y 2 colores. Filuna arma las piezas en la cama de cada impresora, con espacio entre ellas, y las divide en más camas cuando no caben."],
		["1 correção", "1 corrección"],
		["2 correções", "2 correcciones"],
		["Chaveiro do cliente", "Chaveiro do cliente"],   // dado do usuário sem tradução fica igual
		["1.234,56", "1.234,56"],
	],
};
const dics = { pt: null, en: en, es: es };
for (const lingua of ["pt", "es", "en"]) {
	const F = tradutor(lingua, dics[lingua]);
	if (!F) { falhou(lingua + ": traduzir.js não criou FilunaI18n"); continue; }
	const esperadoIdioma = lingua;
	if (F.idioma() != esperadoIdioma) falhou(lingua + ": FilunaI18n.idioma() deu " + F.idioma());
	if (F.ativo() != (lingua != "pt")) falhou(lingua + ": FilunaI18n.ativo() deu " + F.ativo());
	let erros = 0;
	for (const [pt, esperado] of casos[lingua]) {
		const r = F.t(pt);
		if (r !== esperado) { erros++; falhou(lingua + ": " + JSON.stringify(pt) + " -> " + JSON.stringify(r) + " (esperado " + JSON.stringify(esperado) + ")"); }
	}
	if (!erros) console.log("ok: traduzir.js em " + lingua + " (" + casos[lingua].length + " casos)");
}

// Toda frase e todo padrão do espanhol precisa compilar e cada frase precisa voltar a própria tradução.
{
	const F = tradutor("es", es);
	let volta = 0;
	for (const k of Object.keys(es.frases)) if (F.t(k) !== es.frases[k]) { volta++; if (volta <= 5) falhou("es: a frase " + JSON.stringify(k) + " não volta igual: " + JSON.stringify(F.t(k))); }
	if (!volta) console.log("ok: as " + Object.keys(es.frases).length + " frases do es.json voltam iguais");
}

if (falhas) {
	console.log("\n" + falhas + " falha(s)");
	process.exit(1);
}
console.log("\ntudo certo");
