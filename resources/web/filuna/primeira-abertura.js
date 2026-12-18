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
			titulo: "Bem-vindo ao Filuna", sub: "Escolha onde você está. A moeda vem sozinha.",
			pais: "País", idioma: "Idioma do programa", tMoeda: "Moeda", busca: "Procurar país", nada: "Nenhum país com esse nome.",
			notaIdioma: "O idioma é livre: dá para morar em qualquer país e usar o Filuna em português.",
			moedaTexto: "Preços, orçamentos e ofertas em {m}", auto: "✓ Escolhida pelo país",
			resumo: "COMO FICA", programa: "Programa em {i}",
			exemplo: "1 kg de PLA, por exemplo: {v}",
			depois: "Dá para trocar depois em Configurações", continuar: "Começar", salvando: "Salvando…",
			erro: "Não deu para salvar agora. Tente de novo.",
			demo: "Modo demonstração: a tela está aberta fora do Filuna e nada é salvo.",
			demoFeito: "Modo demonstração: o Filuna guardaria o país {p} (moeda {m}) e o idioma {i}."
		},
		es: {
			titulo: "Bienvenido a Filuna", sub: "Elige dónde estás. La moneda viene sola.",
			pais: "País", idioma: "Idioma del programa", tMoeda: "Moneda", busca: "Buscar país", nada: "Ningún país con ese nombre.",
			notaIdioma: "El idioma es libre: puedes vivir en cualquier país y usar Filuna en español.",
			moedaTexto: "Precios, presupuestos y ofertas en {m}", auto: "✓ Elegida por el país",
			resumo: "CÓMO QUEDA", programa: "Programa en {i}",
			exemplo: "1 kg de PLA, por ejemplo: {v}",
			depois: "Puedes cambiarlo después en Configuración", continuar: "Empezar", salvando: "Guardando…",
			erro: "No se pudo guardar ahora. Inténtalo otra vez.",
			demo: "Modo demostración: la pantalla está abierta fuera de Filuna y no se guarda nada.",
			demoFeito: "Modo demostración: Filuna guardaría el país {p} (moneda {m}) y el idioma {i}."
		},
		en: {
			titulo: "Welcome to Filuna", sub: "Choose where you are. The currency comes with it.",
			pais: "Country", idioma: "Program language", tMoeda: "Currency", busca: "Search country", nada: "No country with that name.",
			notaIdioma: "The language is free: you can live in any country and use Filuna in English.",
			moedaTexto: "Prices, quotes and deals in {m}", auto: "✓ Set by the country",
			resumo: "HOW IT LOOKS", programa: "Program in {i}",
			exemplo: "1 kg of PLA, for example: {v}",
			depois: "You can change this later in Settings", continuar: "Start", salvando: "Saving…",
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

	function semAcento(t) { return String(t || "").normalize("NFD").replace(/[\u0300-\u036f]/g, "").toLowerCase(); }
	function bandeira(c) {
		return '<img src="https://flagcdn.com/w40/' + esc(c.toLowerCase()) + '.png" alt="" onerror="this.outerHTML=\'<span class=sem>' + esc(c) + '</span>\'">';
	}
	// Nome da moeda no idioma da tela ("Euro", "Real brasileño"); sem o recurso do navegador, o código.
	function nomeMoeda(m) {
		try { var n = new Intl.DisplayNames([estado.idioma == "pt" ? "pt-BR" : estado.idioma], { type: "currency" }).of(m); return n.charAt(0).toUpperCase() + n.slice(1); }
		catch (e) { return m; }
	}
	function pintarPaises() {
		var t = T(), q = semAcento($("busca").value);
		var lista = PAISES.filter(function (x) { return !q || semAcento(x[estado.idioma] || x.pt).indexOf(q) >= 0 || semAcento(x.pt).indexOf(q) >= 0 || x.codigo.toLowerCase() == q; });
		$("paises").innerHTML = lista.length ? lista.map(function (x) {
			return '<button type="button" class="pais" data-ajuda="primeira_abertura.pais" data-pais="' + esc(x.codigo) + '" aria-pressed="' + (x.codigo == estado.pais) + '">' +
				bandeira(x.codigo) + "<span>" + esc(x[estado.idioma] || x.pt) + "</span><small>" + esc(x.moeda) + "</small></button>";
		}).join("") : '<div class="vazio">' + esc(t.nada) + "</div>";
	}
	function desenhar() {
		var t = T(), p = achar(estado.pais) || PAISES[0];
		document.documentElement.lang = estado.idioma == "pt" ? "pt-BR" : estado.idioma;
		document.title = t.titulo;
		$("titulo").textContent = t.titulo;
		$("sub").textContent = t.sub;
		$("tPais").textContent = t.pais;
		$("tIdioma").textContent = t.idioma;
		$("tMoeda").textContent = t.tMoeda;
		$("busca").placeholder = t.busca;
		$("notaIdioma").textContent = t.notaIdioma;
		$("depois").textContent = t.depois;
		$("continuar").textContent = estado.salvando ? t.salvando : t.continuar;
		$("continuar").disabled = estado.salvando;
		pintarPaises();
		$("idiomas").innerHTML = IDIOMAS.map(function (x) {
			return '<button type="button" class="idioma" data-ajuda="primeira_abertura.idioma" data-idioma="' + x[0] + '" lang="' + x[0] + '" aria-pressed="' + (x[0] == estado.idioma) + '">' + x[1] + "</button>";
		}).join("");
		if (p && F) {
			var nome = nomeMoeda(p.moeda);
			$("simbolo").textContent = F.simboloDe(p.moeda, p.codigo);
			$("moedaNome").textContent = nome;
			$("moedaTexto").textContent = preencher(t.moedaTexto, { m: estado.idioma == "en" ? nome : nome.charAt(0).toLowerCase() + nome.slice(1) });
			$("moedaAuto").textContent = t.auto;
			$("resumo").innerHTML = '<span class="t">' + esc(t.resumo) + "</span>" +
				"<span>" + bandeira(p.codigo).replace("<img ", '<img style="width:20px;height:14px;border-radius:2px;vertical-align:-2px;margin-right:6px" ') + "<b>" + esc(p[estado.idioma] || p.pt) + "</b></span>" +
				"<span>" + esc(preencher(t.programa, { i: "\u0001" })).replace("\u0001", "<b>" + esc(nomeIdioma(estado.idioma)) + "</b>") + "</span>" +
				"<span>" + esc(preencher(t.exemplo, { v: "\u0001" })).replace("\u0001", "<b>" + esc(F.formatarMoeda(F.precoExemploKg(p.moeda), p.moeda, p.codigo)) + "</b>") + "</span>";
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
	document.addEventListener("input", function (e) { if (e.target && e.target.id == "busca") pintarPaises(); });
	// O país escolhido aparece na lista sem o cliente rolar.
	function mostrarEscolhido() { var b = document.querySelector('.pais[aria-pressed="true"]'); if (b && b.scrollIntoView) b.scrollIntoView({ block: "nearest" }); }

	// Começa com o idioma atual do programa e o país da região do Windows; sem a ponte, pelo navegador (demonstração).
	function comecar(d) {
		d = d || {};
		estado.idioma = idiomaValido(d.idioma);
		// Idioma livre (regra de 17/12/2026): tocar num país não troca o idioma; só o cliente troca. O país trava a moeda.
		estado.idiomaEscolhido = true;
		estado.pais = achar(d.pais_sugerido) ? d.pais_sugerido : sugerirPais(d.regiao_windows, estado.idioma);
		desenhar();
		mostrarEscolhido();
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
