/* Primeira abertura (expansão §3.9): "Em que país você está?" e "Em que idioma quer usar o Filuna?".
 * - Aparece uma vez, só numa instalação nova (FilunaPrimeiraAbertura.cpp decide). Quem já usava nunca vê.
 * - O país define a moeda (tabela de ponte.js, a mesma do C++ em FilunaPaises.cpp). O idioma é livre: o sugerido
 *   é o atual do programa e não muda ao tocar num país (17/12/2026).
 * - O preço de 1 kg de PLA é só um exemplo de formato (não é cotação nem preço de loja).
 * - Esta tela tem os próprios textos em pt, es e en (a tela muda de idioma junto com a escolha), por isso o corpo
 *   tem a classe "sem-traducao" e o tradutor das telas não mexe nela.
 * - Fora do Filuna (aberta direto no navegador) a ponte não responde: entra o modo demonstração, que mostra tudo e
 *   não salva nada. */
(function () {
	"use strict";
	var TEXTOS = {
		pt: {
			titulo: "Bem-vindo ao Filuna", sub: "Dois passos e está pronto",
			pais: "Em que país você está?", idioma: "Em que idioma quer usar o Filuna?",
			moeda: "Moeda: {m}. Filamento, ofertas e preços em {s}",
			exemplo: "1 kg de PLA, por exemplo: {v}", exemploNota: "Só um exemplo para mostrar o formato. Não é preço de loja.",
			depois: "Dá para trocar depois em Configurações", continuar: "Continuar", salvando: "Salvando…",
			erro: "Não deu para salvar agora. Tente de novo.",
			demo: "Modo demonstração: a tela está aberta fora do Filuna e nada é salvo.",
			demoFeito: "Modo demonstração: o Filuna guardaria o país {p} (moeda {m}) e o idioma {i}."
		},
		es: {
			titulo: "Bienvenido a Filuna", sub: "Dos pasos y listo",
			pais: "¿En qué país estás?", idioma: "¿En qué idioma quieres usar Filuna?",
			moeda: "Moneda: {m}. Filamento, ofertas y precios en {s}",
			exemplo: "1 kg de PLA, por ejemplo: {v}", exemploNota: "Solo un ejemplo para mostrar el formato. No es un precio de tienda.",
			depois: "Puedes cambiarlo después en Configuración", continuar: "Continuar", salvando: "Guardando…",
			erro: "No se pudo guardar ahora. Inténtalo otra vez.",
			demo: "Modo demostración: la pantalla está abierta fuera de Filuna y no se guarda nada.",
			demoFeito: "Modo demostración: Filuna guardaría el país {p} (moneda {m}) y el idioma {i}."
		},
		en: {
			titulo: "Welcome to Filuna", sub: "Two steps and you're ready",
			pais: "Which country are you in?", idioma: "Which language do you want to use Filuna in?",
			moeda: "Currency: {m}. Filament, deals and prices in {s}",
			exemplo: "1 kg of PLA, for example: {v}", exemploNota: "Just an example to show the format. Not a store price.",
			depois: "You can change this later in Settings", continuar: "Continue", salvando: "Saving…",
			erro: "Couldn't save right now. Please try again.",
			demo: "Demo mode: this screen is open outside Filuna and nothing is saved.",
			demoFeito: "Demo mode: Filuna would save the country {p} (currency {m}) and the language {i}."
		}
	};
	// Nome de cada idioma na própria língua (assim quem não lê português acha o seu).
	var IDIOMAS = [["pt", "Português"], ["es", "Español"], ["en", "English"]];

	var F = window.Filuna;
	var PAISES = F && F.paises ? F.paises() : [];
	var estado = { pais: "BR", idioma: "pt", idiomaEscolhido: false, demo: false, salvando: false };

	function $(id) { return document.getElementById(id); }
	function esc(s) { return String(s == null ? "" : s).replace(/[&<>"']/g, function (c) { return { "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]; }); }
	function achar(c) { c = String(c || "").toUpperCase(); for (var i = 0; i < PAISES.length; i++) if (PAISES[i].codigo == c) return PAISES[i]; return null; }
	function T() { return TEXTOS[estado.idioma] || TEXTOS.pt; }
	function preencher(modelo, valores) { return modelo.replace(/\{(\w)\}/g, function (_, k) { return valores[k] == null ? "" : valores[k]; }); }

	// País sugerido pela região do Windows ("es-ar" -> AR) ou, sem ela, pelo idioma do navegador. Sem pista: Brasil.
	function sugerirPais(regiao, idioma) {
		var r = String(regiao || "").toLowerCase().replace("_", "-"), partes = r.split("-"), cod = (partes[1] || "").toUpperCase();
		if (achar(cod)) return cod;
		var l = String(idioma || "").slice(0, 2).toLowerCase();
		return l == "en" ? "US" : l == "es" ? "ES" : "BR";
	}
	function idiomaValido(l) { l = String(l || "").slice(0, 2).toLowerCase(); return TEXTOS[l] ? l : "pt"; }

	function desenhar() {
		var t = T(), p = achar(estado.pais) || PAISES[0];
		document.documentElement.lang = estado.idioma == "pt" ? "pt-BR" : estado.idioma;
		document.title = t.titulo;
		$("titulo").textContent = t.titulo;
		$("sub").textContent = t.sub;
		$("tPais").textContent = t.pais;
		$("tIdioma").textContent = t.idioma;
		$("depois").textContent = t.depois;
		$("continuar").textContent = estado.salvando ? t.salvando : t.continuar;
		$("continuar").disabled = estado.salvando;
		$("paises").innerHTML = PAISES.map(function (x) {
			return '<button type="button" class="pais" data-ajuda="primeira_abertura.pais" data-pais="' + esc(x.codigo) + '" aria-pressed="' + (x.codigo == estado.pais) + '">' +
				"<span>" + esc(x[estado.idioma] || x.pt) + "</span><small>" + esc(x.moeda) + "</small></button>";
		}).join("");
		$("idiomas").innerHTML = IDIOMAS.map(function (x) {
			return '<button type="button" class="idioma" data-ajuda="primeira_abertura.idioma" data-idioma="' + x[0] + '" lang="' + x[0] + '" aria-pressed="' + (x[0] == estado.idioma) + '">' + x[1] + "</button>";
		}).join("");
		if (p && F) {
			$("moeda").innerHTML = esc(preencher(t.moeda, { m: "\u0001", s: F.simboloDe(p.moeda, p.codigo) })).replace("\u0001", "<b>" + esc(p.moeda) + "</b>");
			$("exemplo").textContent = preencher(t.exemplo, { v: F.formatarMoeda(F.precoExemploKg(p.moeda), p.moeda, p.codigo) });
			$("exemploNota").textContent = t.exemploNota;
		}
		var aviso = $("aviso");
		aviso.hidden = !estado.demo && !estado.erro;
		aviso.textContent = estado.erro ? t.erro : estado.demoFeito ? preencher(t.demoFeito, { p: p ? p[estado.idioma] : "", m: p ? p.moeda : "", i: nomeIdioma(estado.idioma) }) : t.demo;
	}
	function nomeIdioma(l) { for (var i = 0; i < IDIOMAS.length; i++) if (IDIOMAS[i][0] == l) return IDIOMAS[i][1]; return l; }

	function escolherPais(c) {
		var p = achar(c);
		if (!p) return;
		estado.pais = p.codigo;
		if (!estado.idiomaEscolhido) estado.idioma = p.idioma;   // o sugerido acompanha o país até o cliente escolher
		estado.erro = false;
		desenhar();
	}
	function escolherIdioma(l) {
		estado.idioma = idiomaValido(l);
		estado.idiomaEscolhido = true;
		estado.erro = false;
		desenhar();
	}

	function continuar() {
		if (estado.salvando) return;
		if (estado.demo) { estado.demoFeito = true; desenhar(); return; }
		estado.salvando = true;
		estado.erro = false;
		desenhar();
		F.nativo("primeira.salvar", { pais: estado.pais, idioma: estado.idioma }).then(function () {
			// O programa fecha a janela (e troca o idioma, se mudou).
		}, function () {
			estado.salvando = false;
			estado.erro = true;
			desenhar();
		});
	}

	document.addEventListener("click", function (e) {
		var b = e.target.closest ? e.target.closest("button") : null;
		if (!b) return;
		if (b.dataset.pais) escolherPais(b.dataset.pais);
		else if (b.dataset.idioma) escolherIdioma(b.dataset.idioma);
		else if (b.id == "continuar") continuar();
	});
	document.addEventListener("keydown", function (e) { if (e.key == "Enter" && document.activeElement == document.body) continuar(); });

	// Começa com o idioma atual do programa e o país da região do Windows; sem a ponte, pelo navegador (demonstração).
	function comecar(d) {
		d = d || {};
		estado.idioma = idiomaValido(d.idioma);
		// Idioma livre (regra de 17/12/2026): tocar num país não troca o idioma; só o cliente troca. O país trava a moeda.
		estado.idiomaEscolhido = true;
		estado.pais = achar(d.pais_sugerido) ? d.pais_sugerido : sugerirPais(d.regiao_windows, estado.idioma);
		desenhar();
	}
	if (!F || !F.nativo || !PAISES.length) {
		// Sem ponte.js nem a tabela de países não há o que mostrar.
		document.body.textContent = "Esta tela precisa do ponte.js do Filuna.";
		return;
	}
	desenhar();
	F.nativo("primeira.dados").then(comecar, function () {
		var nav = navigator.language || "pt-BR";
		estado.demo = true;
		comecar({ idioma: nav, regiao_windows: nav });
	});
})();
