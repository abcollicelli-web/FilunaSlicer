// Teste do cartão de Autoajuda das telas Filuna (autoajuda.js). Roda fora do navegador, sem instalar nada:
//   node resources/web/filuna/autoajuda.test.js
// Confere, numa página de mentira (DOM mínimo feito aqui):
//  1. com a preferência "interface.autoajuda" ligada, passar o mouse num elemento com data-ajuda mostra o cartão
//     (título e texto da chave), tira a dica de sempre (title) enquanto ele está na tela e devolve ao sair;
//  2. o foco do teclado também mostra; Esc e clique escondem; chave sem texto não mostra nada;
//  3. com a preferência desligada não aparece nada e o title fica como era; desligar com o cartão aberto esconde;
//  4. em inglês e em espanhol o cartão sai traduzido pelo dicionário das telas (i18n/en.json e es.json, pelo
//     traduzir.js de verdade).
"use strict";
const fs = require("fs");
const path = require("path");
const vm = require("vm");
const assert = require("assert");

const pasta = __dirname;
const codigo = fs.readFileSync(path.join(pasta, "autoajuda.js"), "utf8");
const textosJs = fs.readFileSync(path.join(pasta, "autoajuda-textos.js"), "utf8");
const tradutorJs = fs.readFileSync(path.join(pasta, "i18n", "traduzir.js"), "utf8");
const DIC = { en: JSON.parse(fs.readFileSync(path.join(pasta, "i18n", "en.json"), "utf8")),
	es: JSON.parse(fs.readFileSync(path.join(pasta, "i18n", "es.json"), "utf8")) };

// ---------- DOM mínimo ----------
class No {
	constructor(tag) { this.tagName = tag.toUpperCase(); this.nodeType = 1; this.attrs = {}; this.filhos = []; this.parentNode = null;
		this.style = {}; this.textContent = ""; this.className = ""; this.id = ""; }
	setAttribute(k, v) { this.attrs[k] = String(v); if (k == "id") this.id = String(v); }
	getAttribute(k) { return k in this.attrs ? this.attrs[k] : null; }
	removeAttribute(k) { delete this.attrs[k]; }
	appendChild(n) { n.parentNode = this; this.filhos.push(n); return n; }
	removeChild(n) { this.filhos = this.filhos.filter((x) => x !== n); n.parentNode = null; return n; }
	getBoundingClientRect() { return { left: 100, top: 100, right: 180, bottom: 130, width: 80, height: 30 }; }
	get offsetWidth() { return 300; }
	get offsetHeight() { return 90; }
}

function pagina(idioma, prefs) {
	const ouvDoc = {}, ouvJan = {}, ouvFiluna = {}, relogios = [];
	const head = new No("head"), body = new No("body"), html = new No("html");
	html.appendChild(head); html.appendChild(body);
	const document = {
		nodeType: 9, readyState: "complete", head, body, documentElement: html,
		createElement: (t) => new No(t),
		createTreeWalker: () => ({ nextNode: () => null }),
		getElementById(id) {
			const busca = (n) => { if (n.id == id) return n; for (const f of n.filhos) { const r = busca(f); if (r) return r; } return null; };
			return busca(html);
		},
		addEventListener(tipo, fn) { (ouvDoc[tipo] = ouvDoc[tipo] || []).push(fn); },
	};
	html.parentNode = document;
	const ctx = {
		console, document, Promise, JSON, Math, String, Object, Array, Map, WeakMap, RegExp,
		MutationObserver: class { observe() {} },
		NodeFilter: { SHOW_ELEMENT: 1, SHOW_TEXT: 4 },
		location: { protocol: "file:", pathname: "/x.html" },
		innerWidth: 1280, innerHeight: 800,
		setTimeout(fn) { relogios.push(fn); return relogios.length; },
		clearTimeout(n) { relogios[n - 1] = null; },
		addEventListener(tipo, fn) { (ouvJan[tipo] = ouvJan[tipo] || []).push(fn); },
		FILUNA_IDIOMA: idioma,
		Filuna: {
			prefs: () => Promise.resolve(prefs),
			ouvir(nome, fn) { (ouvFiluna[nome] = ouvFiluna[nome] || []).push(fn); },
		},
	};
	if (idioma != "pt") ctx.FILUNA_I18N = DIC[idioma];
	ctx.window = ctx;
	vm.createContext(ctx);
	if (idioma != "pt") vm.runInContext(tradutorJs, ctx);
	vm.runInContext(textosJs, ctx);
	vm.runInContext(codigo, ctx);
	const evento = (tipo, alvo, extra) => (ouvDoc[tipo] || []).forEach((fn) => fn(Object.assign({ target: alvo }, extra || {})));
	return {
		ctx, body, A: ctx.FilunaAutoajuda,
		botao(chave, titulo) {
			const b = new No("button");
			b.setAttribute("data-ajuda", chave);
			if (titulo) b.setAttribute("title", titulo);
			const dentro = new No("span"); b.appendChild(dentro);   // um ícone dentro do botão
			body.appendChild(b);
			return b;
		},
		passar(el) { evento("mouseover", el); },
		sair(el) { evento("mouseout", el, { relatedTarget: body }); },
		focar(el) { evento("focusin", el); },
		tecla(k) { evento("keydown", body, { key: k }); },
		clicar(el) { evento("mousedown", el); },
		esperar() { const l = relogios.splice(0); l.forEach((fn) => fn && fn()); },
		cartao() { return ctx.document.getElementById("fl-autoajuda"); },
		avisar(nome, dados) { (ouvFiluna[nome] || []).forEach((fn) => fn(dados)); },
	};
}

const espera = () => new Promise((r) => setImmediate(r));
let ok = 0;
function confere(nome, fn) { fn(); ok++; console.log("ok: " + nome); }

(async function () {
	const T = vm.runInNewContext(textosJs.replace("window.FILUNA_AUTOAJUDA", "this.X") + ";this.X", {});
	const chave = "inicio.menu_parametricos";
	assert.ok(T[chave], "falta o texto da chave de exemplo " + chave);

	// 1 e 2. Ligada (sem valor guardado = ligada, como no programa)
	const p = pagina("pt", {});
	await espera();
	confere("preferência sem valor guardado conta como ligada", () => { assert.strictEqual(p.A.ligada(), true); assert.strictEqual(p.A.lida(), true); });
	const b = p.botao(chave, "Paramétricos");
	confere("passar o mouse mostra o cartão depois da espera, com título e texto da chave", () => {
		p.passar(b.filhos[0]);   // o mouse entra pelo ícone de dentro: vale a chave do botão
		assert.strictEqual(p.cartao(), null, "não pode aparecer antes da espera");
		p.esperar();
		const c = p.cartao();
		assert.ok(c, "o cartão não apareceu");
		assert.strictEqual(c.getAttribute("data-chave"), chave);
		assert.strictEqual(c.filhos[0].textContent, T[chave].titulo);
		assert.strictEqual(c.filhos[1].textContent, T[chave].texto);
		assert.ok(/sem-traducao/.test(c.className), "o cartão já vai traduzido; o tradutor não pode mexer");
		assert.strictEqual(b.getAttribute("title"), null, "a dica de sempre sai enquanto o cartão está na tela");
		assert.strictEqual(b.getAttribute("aria-describedby"), "fl-autoajuda");
	});
	confere("sair com o mouse esconde o cartão e devolve a dica de sempre", () => {
		p.sair(b);
		assert.strictEqual(p.cartao(), null);
		assert.strictEqual(b.getAttribute("title"), "Paramétricos");
		assert.strictEqual(b.getAttribute("aria-describedby"), null);
	});
	confere("foco do teclado mostra na hora; Esc esconde", () => {
		p.focar(b);
		assert.ok(p.cartao());
		p.tecla("Escape");
		assert.strictEqual(p.cartao(), null);
		assert.strictEqual(b.getAttribute("title"), "Paramétricos");
	});
	confere("clicar esconde o cartão", () => {
		p.focar(b); assert.ok(p.cartao());
		p.clicar(b); assert.strictEqual(p.cartao(), null);
	});
	confere("chave sem texto não mostra nada", () => {
		const x = p.botao("nao.existe", "Dica");
		p.passar(x); p.esperar();
		assert.strictEqual(p.cartao(), null);
		assert.strictEqual(x.getAttribute("title"), "Dica");
	});
	confere("desligar com o cartão aberto esconde na hora", () => {
		p.focar(b); assert.ok(p.cartao());
		p.avisar("preferencias", { valores: { "interface.autoajuda": false } });
		assert.strictEqual(p.cartao(), null);
		assert.strictEqual(p.A.ligada(), false);
		p.passar(b); p.esperar();
		assert.strictEqual(p.cartao(), null);
		p.A.ligar(true);   // o rodapé liga de novo
		p.passar(b); p.esperar();
		assert.ok(p.cartao());
	});

	// 3. Desligada: nada novo aparece
	const d = pagina("pt", { "interface.autoajuda": false });
	await espera();
	confere("com a autoajuda desligada não aparece nada e a dica de sempre fica", () => {
		assert.strictEqual(d.A.ligada(), false);
		const x = d.botao(chave, "Paramétricos");
		d.passar(x); d.esperar(); d.focar(x);
		assert.strictEqual(d.cartao(), null);
		assert.strictEqual(x.getAttribute("title"), "Paramétricos");
		assert.strictEqual(x.getAttribute("aria-describedby"), null);
		assert.strictEqual(d.body.filhos.length, 1, "nada pode ser acrescentado à tela");
	});

	// 4. Idioma: o cartão sai no idioma do programa
	for (const lingua of ["en", "es"]) {
		const q = pagina(lingua, {});
		await espera();
		confere("em " + (lingua == "en" ? "inglês" : "espanhol") + " o cartão sai traduzido", () => {
			const x = q.botao(chave);
			q.passar(x); q.esperar();
			const c = q.cartao();
			assert.ok(c);
			assert.strictEqual(c.filhos[0].textContent, DIC[lingua].frases[T[chave].titulo]);
			assert.strictEqual(c.filhos[1].textContent, DIC[lingua].frases[T[chave].texto]);
			assert.notStrictEqual(c.filhos[1].textContent, T[chave].texto);
			// todas as chaves têm título e texto no idioma
			const faltam = Object.keys(T).filter((k) => !q.A.texto(k) || q.A.texto(k).texto == T[k].texto && !(T[k].texto in DIC[lingua].frases));
			assert.deepStrictEqual(faltam, []);
		});
	}
	console.log("\ntudo certo (" + ok + " conferências)");
})().catch((e) => { console.log("FALHOU  " + (e && e.message)); process.exitCode = 1; });
