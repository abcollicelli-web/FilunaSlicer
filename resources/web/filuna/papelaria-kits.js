// Filuna Gráfica e Papelaria — kits em 5 passos (2.5.120, item #19). Projeto: claude/GRAFICA-INTERFACE-119.md.
// 1 Festa e kit · 2 Personalizar · 3 Folhas · 4 Produzir · 5 Entregar. Mora no Meu espaço (seção papelaria), ao lado de
// "Minhas artes" (papelaria.js), que continua sendo o caminho do "Começar do zero".
// Kits e projetos vêm do servidor (/papelaria/kits e /papelaria/projetos). O cliente não edita o desenho: só troca os
// textos dos campos e as três cores. Impressão SEMPRE a 100%, pela mesma moldura de impressão das Minhas artes.
// Usa de meu-espaco.html: el(), titulo(), E, precisaConta(), falha(). Usa de papelaria.js: window.papelariaFolha.
(function () {
	"use strict";
	var PASSOS = ["Festa e kit", "Personalizar", "Folhas", "Produzir", "Entregar"];
	var FOLHAS = { A4: [210, 297], A3: [297, 420], Carta: [215.9, 279.4], "Ofício": [215.9, 355.6] };
	var ESPACO = 3, MARGEM = 8;
	var PALETAS = [["#FF2E8A", "#FFF1F7", "#3A2A4D"], ["#7B4BFF", "#F4F0FF", "#22202B"], ["#FF6B1A", "#FFF4EC", "#3B2A1E"],
		["#1E9E8A", "#EEFAF7", "#1F3330"], ["#2F6FE4", "#EEF4FF", "#1D2740"], ["#7A8F6A", "#FBF8F2", "#3D3A35"], ["#C9A227", "#FFFBEA", "#33301F"], ["#222222", "#FFFFFF", "#222222"]];
	var st = { passo: 1, kits: null, projetos: null, tema: "", busca: "", proj: null, peca: 0, folhaVista: 0, salvo: "", erro: "", relogio: 0 };

	// ------------------------------------------------------------------ contas puras (exportadas para o teste)
	function esc(t) { return String(t == null ? "" : t).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;"); }

	// Pinta o modelo: cores da paleta e textos dos campos. modo: "arte" (tira o corte), "corte" (só corte e vinco), "tudo".
	function pintar(svg, paleta, valores, modo) {
		var s = String(svg);
		s = s.replace(/<text data-campo="([^"]+)"([^>]*)>[^<]*<\/text>/g, function (_, c, resto) {
			var v = valores && valores[c] != null ? valores[c] : null;
			return v == null ? _ : '<text data-campo="' + c + '"' + resto + ">" + esc(v) + "</text>";
		});
		s = s.replace(/data-cor="(principal|apoio|detalhe)"/g, function (m, k) { return 'fill="' + corHex(paleta[k]) + '" ' + m; });
		s = s.replace(/data-cor-traco="(principal|apoio|detalhe)"/g, function (m, k) { return 'stroke="' + corHex(paleta[k]) + '" ' + m; });
		if (modo == "arte") s = s.replace(/<g data-destino="(corte|vinco)"[^>]*>[\s\S]*?<\/g>/g, "");
		if (modo == "guia") s = s.replace(/<g data-destino="vinco"[^>]*>[\s\S]*?<\/g>/g, "").replace(/(<g data-destino="corte" fill="none") stroke="[^"]*" stroke-width="[^"]*"/, '$1 stroke="#b9b9b9" stroke-width="0.12"');
		if (modo == "corte") s = s.replace(/<g data-destino="arte">[\s\S]*?<\/g>(?=<g data-destino=|<\/svg>)/, "");
		return s;
	}

	function validar(peca, valores) {
		var erros = {};
		(peca.campos || []).forEach(function (c) {
			var v = String(valores && valores[c.id] != null ? valores[c.id] : "").trim();
			if (!v && c.obrigatorio) erros[c.id] = "Preencha este campo.";
			else if (v.length > c.max) erros[c.id] = "Não cabe: use até " + c.max + " letras.";
		});
		return erros;
	}
	function validarLista(peca, item) {
		if (!temLista(item)) return "";
		var c = peca.campos.filter(function (x) { return x.id == item.lista.campo; })[0];
		if (!c) return "";
		var ruins = item.lista.valores.filter(function (v) { return v.length > c.max; });
		return ruins.length ? "Não cabe: “" + ruins[0] + "” passa de " + c.max + " letras." : "";
	}

	// Quantas peças cabem na folha (grade, a peça não gira dentro da grade; a folha pode deitar) e quantas folhas precisa.
	function encaixe(folha, lw, lh, qtd) {
		var f = FOLHAS[folha] || FOLHAS.A4, melhor = null;
		[[f[0], f[1]], [f[1], f[0]]].forEach(function (d, deitada) {
			var uw = d[0] - 2 * MARGEM, uh = d[1] - 2 * MARGEM;
			var col = Math.max(0, Math.floor((uw + ESPACO) / (lw + ESPACO))), lin = Math.max(0, Math.floor((uh + ESPACO) / (lh + ESPACO)));
			if (!melhor || col * lin > melhor.porFolha)
				melhor = { porFolha: col * lin, colunas: col, linhas: lin, larg: d[0], alt: d[1], deitada: !!deitada,
					x0: MARGEM + (uw - (col * lw + (col - 1) * ESPACO)) / 2, y0: MARGEM + (uh - (lin * lh + (lin - 1) * ESPACO)) / 2 };
		});
		melhor.folhas = melhor.porFolha ? Math.ceil(qtd / melhor.porFolha) : 0;
		melhor.aproveitamento = melhor.porFolha ? Math.round(Math.min(qtd, melhor.porFolha) * lw * lh / (melhor.larg * melhor.alt) * 100) : 0;
		return melhor;
	}

	// Uma folha em mm de verdade. copias = lista com o SVG já pintado de cada cópia desta folha. modo "corte" desenha só o corte.
	function svgFolha(m, peca, copias, modo) {
		var s = '<svg xmlns="http://www.w3.org/2000/svg" width="' + m.larg + 'mm" height="' + m.alt + 'mm" viewBox="0 0 ' + m.larg + " " + m.alt + '">' +
			(modo == "corte" ? "" : '<rect width="100%" height="100%" fill="#fff"/>');
		copias.forEach(function (svg, i) {
			var x = m.x0 + (i % m.colunas) * (peca.largura_mm + ESPACO), y = m.y0 + Math.floor(i / m.colunas) * (peca.altura_mm + ESPACO);
			s += svg.replace(/^<svg /, '<svg x="' + x.toFixed(2) + '" y="' + y.toFixed(2) + '" ').replace(/width="[\d.]+mm" height="[\d.]+mm"/, 'width="' + peca.largura_mm + '" height="' + peca.altura_mm + '"');
		});
		if (modo != "corte") {     // três cantos de registro: a cortadora (ou a régua) acha a folha por eles
			[[4, 4], [m.larg - 4, 4], [4, m.alt - 4]].forEach(function (p) {
				s += '<path d="M' + (p[0] - 3) + " " + p[1] + "h6M" + p[0] + " " + (p[1] - 3) + 'v6" stroke="#000" stroke-width="0.25" fill="none"/>';
			});
		}
		return s + "</svg>";
	}

	// As folhas de uma peça: cada uma com as cópias que leva. Com lista de nomes, cada cópia sai com um nome.
	function folhasDaPeca(proj, kit, i) {
		var peca = kit.pecas[i], item = proj.pecas[i], nomes = temLista(item) ? item.lista.valores : null;
		var qtd = quantos(item), m = encaixe(proj.folha, peca.largura_mm, peca.altura_mm, qtd), folhas = [];
		for (var f = 0; f < m.folhas; f++) {
			var copias = [], modoCorte = [];
			for (var k = f * m.porFolha; k < Math.min(qtd, (f + 1) * m.porFolha); k++) {
				var v = item.valores;
				if (nomes) { v = {}; Object.keys(item.valores).forEach(function (c) { v[c] = item.valores[c]; }); v[item.lista.campo] = nomes[k]; }
				copias.push(pintar(peca.svg, proj.paleta, v, proj.guia === false ? "arte" : "guia")); modoCorte.push(pintar(peca.svg, proj.paleta, v, "corte"));
			}
			folhas.push({ peca: i, indice: f, m: m, arte: svgFolha(m, peca, copias, "arte"), corte: svgFolha(m, peca, modoCorte, "corte"), copias: copias.length });
		}
		return { m: m, folhas: folhas, qtd: qtd };
	}
	function temLista(item) { return !!(item.lista && item.lista.campo && item.lista.valores && item.lista.valores.length); }
	function quantos(item) { return temLista(item) ? item.lista.valores.length : item.quantidade; }

	function corHex(c) { return /^#[0-9a-f]{3,8}$/i.test(c || "") ? c : "#000000"; }
	function novoProjeto(kit) {
		return { id: null, nome: kit.nome, kit: kit.id, folha: "A4", paleta: { principal: kit.paleta.principal, apoio: kit.paleta.apoio, detalhe: kit.paleta.detalhe }, guia: true,
			pecas: kit.pecas.map(function (p) { var v = {}; p.campos.forEach(function (c) { v[c.id] = c.padrao; }); return { id: p.id, quantidade: p.quantidade, valores: v, lista: null }; }),
			feito: {}, custoFolha: 0.6, preco: 0, entrega: "" };
	}
	// Um campo com o mesmo id em várias peças (nome, marca) é digitado uma vez e vale para todas.
	function espalhar(proj, campo, valor) { proj.pecas.forEach(function (it) { if (campo in it.valores) it.valores[campo] = valor; }); }

	function resumo(proj, kit) {
		var folhas = 0, pecas = 0, naoCabe = [];
		kit.pecas.forEach(function (p, i) { var r = folhasDaPeca(proj, kit, i); folhas += r.m.folhas; pecas += r.qtd; if (!r.m.porFolha) naoCabe.push(p.nome); });
		return { folhas: folhas, pecas: pecas, naoCabe: naoCabe, custo: Math.round(folhas * (proj.custoFolha || 0) * 100) / 100 };
	}

	// ------------------------------------------------------------------ servidor
	function kitDe(proj) { return (st.kits || []).filter(function (k) { return k.id == proj.kit; })[0]; }
	function mudou() {
		st.salvo = "Salvando…"; marca();
		clearTimeout(st.relogio);
		st.relogio = setTimeout(gravar, 1500);
	}
	// Uma gravação por projeto de cada vez: o segundo pedido espera e usa o número que o primeiro recebeu.
	function gravar() {
		var p = st.proj; if (!p) return Promise.resolve();
		if (gravando) { gravarDeNovo = p; return gravando; }
		gravando = salvarProjeto(p).then(function () {
			gravando = null;
			var q = gravarDeNovo; gravarDeNovo = null;
			if (q) return (gravando = salvarProjeto(q).then(function () { gravando = null; }));
		});
		return gravando;
	}
	var gravando = null, gravarDeNovo = null;
	function voltarAosKits() {
		clearTimeout(st.relogio);
		var limite = new Promise(function (ok) { setTimeout(ok, 4000); }), feito = gravar();
		st.proj = null; st.passo = 1;
		Promise.race([feito, limite]).then(function () { st.projetos = null; st.kits = null; if (!st.proj) ir(1); });   // a lista vem já com este projeto
	}
	function salvarProjeto(p) {
		var corpo = { nome: p.nome, dados: p }, id = p.id;
		return (id ? Filuna.api("PUT", "/papelaria/projetos/" + id, corpo) : Filuna.api("POST", "/papelaria/projetos", corpo)).then(function (r) {
			if (r && r.projeto) p.id = r.projeto.id;
			st.salvo = "Salvo"; marca();
		}, function (e) { st.salvo = (e && e.erro) || "Sem internet: não consegui salvar agora"; marca(); });
	}
	function marca() { var m = document.getElementById("pkSalvo"); if (m) m.textContent = st.salvo; }

	// ------------------------------------------------------------------ telas
	function estilo() {
		if (document.getElementById("pkEstilo")) return;
		var s = document.createElement("style"); s.id = "pkEstilo";
		s.textContent = ".pk-passos{display:flex;gap:6px;margin:18px 0 20px;flex-wrap:wrap}.pk-passo{flex:1;min-width:120px;display:flex;align-items:center;gap:8px;padding:9px 12px;border-radius:10px;border:1px solid rgba(128,128,128,.28);background:none;color:inherit;font:inherit;text-align:left;cursor:default;opacity:.6}" +
			".pk-passo b{width:24px;height:24px;border-radius:50%;display:grid;place-items:center;font-size:12px;background:rgba(128,128,128,.25);flex:none}.pk-passo.feito{opacity:1;cursor:pointer}.pk-passo.feito b{background:#1E9E8A;color:#fff}.pk-passo.on{opacity:1;border-color:#FF2E8A}.pk-passo.on b{background:#FF2E8A;color:#fff}" +
			".pk-topo{display:flex;gap:10px;align-items:center;flex-wrap:wrap;margin-top:14px}.pk-topo input[type=search]{flex:1;min-width:180px}.pk-chip{padding:7px 14px;border-radius:999px;border:1px solid rgba(128,128,128,.28);background:none;color:inherit;font:inherit;cursor:pointer}.pk-chip.on{background:#FF2E8A;border-color:#FF2E8A;color:#fff}" +
			".pk-grade{display:grid;grid-template-columns:repeat(auto-fill,minmax(250px,1fr));gap:16px;margin-top:18px}.pk-kit{border:1px solid rgba(128,128,128,.28);border-radius:14px;padding:14px;background:rgba(128,128,128,.06);color:inherit;font:inherit;text-align:left;cursor:pointer;display:flex;flex-direction:column;gap:8px}.pk-kit:hover,.pk-kit:focus-visible{border-color:#FF2E8A;outline:none}" +
			".pk-amostra{display:flex;gap:8px;align-items:center;justify-content:center;height:150px;background:rgba(128,128,128,.10);border-radius:10px;padding:10px;overflow:hidden}.pk-amostra svg{max-height:130px;max-width:46%;width:auto;height:auto;box-shadow:0 2px 8px rgba(0,0,0,.18)}" +
			".pk-kit span,.pk-nota{opacity:.75;font-size:13px}.pk-cols{display:grid;grid-template-columns:150px minmax(0,1fr) 300px;gap:18px;align-items:start}.pk-lista{display:flex;flex-direction:column;gap:8px}.pk-mini{border:1px solid rgba(128,128,128,.28);border-radius:10px;padding:8px;background:none;color:inherit;font:inherit;cursor:pointer;display:flex;flex-direction:column;gap:6px;align-items:center}.pk-mini.on{border-color:#FF2E8A}.pk-mini svg{max-width:100%;max-height:90px;width:auto;height:auto}" +
			".pk-palco{background:rgba(128,128,128,.10);border-radius:14px;padding:22px;display:grid;place-items:center;min-height:420px}.pk-palco svg{max-width:100%;max-height:70vh;width:auto;height:auto;box-shadow:0 4px 18px rgba(0,0,0,.22);background:#fff}" +
			".pk-lado{display:flex;flex-direction:column;gap:12px}.pk-cores{display:flex;gap:8px;flex-wrap:wrap}.pk-cor{width:34px;height:34px;border-radius:50%;border:2px solid rgba(128,128,128,.4);cursor:pointer;padding:0;background:linear-gradient(135deg,var(--a) 50%,var(--b) 50%)}.pk-cor.on{border-color:#FF2E8A;box-shadow:0 0 0 2px rgba(255,46,138,.35)}" +
			".pk-campo.ruim input{border-color:#e5484d}.pk-campo small{color:#e5484d;display:block;margin-top:3px}.pk-conta{display:grid;grid-template-columns:1fr auto;gap:6px 12px;padding:12px;border-radius:12px;background:rgba(128,128,128,.08)}.pk-conta b{text-align:right}" +
			".pk-rodape{display:flex;gap:10px;justify-content:space-between;align-items:center;margin-top:20px;flex-wrap:wrap}.pk-trab{display:grid;grid-template-columns:auto 1fr auto auto;gap:12px;align-items:center;padding:12px;border:1px solid rgba(128,128,128,.28);border-radius:12px;margin-top:10px}.pk-trab.feito{opacity:.6}.pk-trab i{width:26px;height:26px;border-radius:50%;display:grid;place-items:center;background:rgba(128,128,128,.25);font-style:normal}.pk-trab.feito i{background:#1E9E8A;color:#fff}" +
			".pk-agora{padding:14px 16px;border-radius:12px;background:rgba(255,46,138,.12);border:1px solid rgba(255,46,138,.4);margin-top:6px}.pk-proj{display:flex;justify-content:space-between;gap:10px;align-items:center;padding:10px 12px;border:1px solid rgba(128,128,128,.28);border-radius:10px;margin-top:8px}.pk-texto{width:100%;min-height:110px;font:inherit;padding:10px;border-radius:10px;border:1px solid rgba(128,128,128,.28);background:none;color:inherit;box-sizing:border-box}" +
			"@media (max-width:1000px){.pk-cols{grid-template-columns:1fr}.pk-lista{flex-direction:row;overflow:auto}.pk-mini{min-width:110px}}";
		document.head.appendChild(s);
	}

	function barra() {
		return '<div class="pk-passos">' + PASSOS.map(function (n, i) {
			var k = i + 1, cls = k == st.passo ? "on" : k < st.passo ? "feito" : "";
			return '<button class="pk-passo ' + cls + '" data-passo="' + k + '" data-ajuda="espaco.papelaria.passo"' + (k < st.passo ? "" : " disabled") + "><b>" + (k < st.passo ? "✓" : k) + "</b>" + E(n) + "</button>";
		}).join("") + "</div>";
	}
	function cabeca(sub) {
		return titulo("Gráfica e Papelaria", st.proj ? st.proj.nome : "Kits prontos para festa e negócio", sub) +
			(st.proj ? '<div class="pk-nota" id="pkSalvo">' + E(st.salvo) + "</div>" : "") + barra() + (st.erro ? '<div class="erro">' + E(st.erro) + "</div>" : "");
	}
	function ligarBarra() {
		el().querySelectorAll("[data-passo]").forEach(function (b) { b.onclick = function () { if (!b.disabled) { st.passo = +b.dataset.passo; tela(); } }; });
	}
	function ir(n) { clearTimeout(st.relogioBusca); st.passo = n; st.erro = ""; tela(); window.scrollTo(0, 0); }

	// Ajusta a letra de cada texto à largura máxima do desenho (a fonte do computador nem sempre é a do modelo).
	function ajustar(raiz) {
		(raiz || el()).querySelectorAll("text[data-larg]").forEach(function (t) {
			try {
				var max = parseFloat(t.getAttribute("data-larg")), w = t.getComputedTextLength();
				if (w > max && w > 0) t.setAttribute("font-size", (parseFloat(t.getAttribute("font-size")) * max / w * 0.98).toFixed(2));
			} catch (e) { /* fora da tela: fica como está */ }
		});
	}

	function tela() {
		if (window.precisaConta && precisaConta("Entre na sua conta Filuna para usar a Gráfica e Papelaria.")) return;
		estilo();
		if (st.kits == null) {
			el().innerHTML = titulo("Gráfica e Papelaria", "Kits prontos para festa e negócio", "") + '<div class="carregando">Carregando…</div>';
			Filuna.api("GET", "/papelaria/kits").then(function (r) { st.kits = r.kits || []; }, function (e) { st.kits = []; st.erro = (e && e.erro) || "Não consegui ler os kits agora."; })
				.then(function () { return Filuna.api("GET", "/papelaria/projetos"); }).then(function (r) { st.projetos = (r && r.projetos) || []; }, function () { st.projetos = []; }).then(tela);
			return;
		}
		[t1, t2, t3, t4, t5][(st.proj ? st.passo : 1) - 1]();
		ligarBarra(); ajustar();
	}

	// Sair de um campo clicando num botão: a tela só se redesenha depois do clique, senão o botão some antes dele.
	var apertado = false;
	if (typeof document != "undefined") document.addEventListener("pointerdown", function () { apertado = true; }, true);
	if (typeof document != "undefined") ["pointerup", "pointercancel"].forEach(function (n) { document.addEventListener(n, function () { setTimeout(function () { apertado = false; }, 0); }, true); });
	function telaDepois() {
		if (!apertado) return tela();
		var p = st.proj, passo = st.passo, peca = st.peca;
		(function espera() { if (apertado) return setTimeout(espera, 30); if (st.proj === p && st.passo === passo && st.peca === peca) tela(); })();
	}

	// ---- 1 Festa e kit
	function t1() {
		st.passo = 1;
		var temas = []; st.kits.forEach(function (k) { if (temas.indexOf(k.tema) < 0) temas.push(k.tema); });
		var b = st.busca.trim().toLowerCase();
		var lista = st.kits.filter(function (k) { return (!st.tema || k.tema == st.tema) && (!b || (k.nome + " " + k.resumo + " " + k.tema).toLowerCase().indexOf(b) >= 0); });
		el().innerHTML = cabeca("Escolha um kit, troque os nomes e as cores, e o Filuna monta as folhas para imprimir e cortar.") +
			'<div class="pk-topo"><input type="search" id="pkBusca" placeholder="Procurar kit" value="' + E(st.busca) + '" data-ajuda="espaco.papelaria.busca">' +
			'<button class="pk-chip' + (st.tema ? "" : " on") + '" data-tema="" data-ajuda="espaco.papelaria.tema">Todos</button>' +
			temas.map(function (t) { return '<button class="pk-chip' + (st.tema == t ? " on" : "") + '" data-tema="' + E(t) + '" data-ajuda="espaco.papelaria.tema">' + E(t) + "</button>"; }).join("") +
			'<button class="btn" id="pkZero" data-ajuda="espaco.papelaria.zero">Começar do zero</button></div>' +
			(lista.length ? '<div class="pk-grade">' + lista.map(function (k) {
				return '<button class="pk-kit" data-kit="' + E(k.id) + '" data-ajuda="espaco.papelaria.kit"><div class="pk-amostra">' +
					k.pecas.slice(0, 2).map(function (p) { return pintar(p.svg, k.paleta, null, "arte").replace(/width="[\d.]+mm" height="[\d.]+mm"/, ""); }).join("") +
					"</div><b>" + E(k.nome) + "</b><span>" + E(k.resumo) + "</span></button>";
			}).join("") + "</div>" : '<div class="pp-vazio">Nenhum kit com esse nome. Apague a busca ou toque em Todos.</div>') +
			(st.projetos && st.projetos.length ? '<h3 class="pp-h">Meus projetos</h3>' + st.projetos.map(function (p) {
				return '<div class="pk-proj"><b>' + E(p.nome) + '</b><span><button class="btn" data-abrir="' + E(p.id) + '" data-ajuda="espaco.papelaria.abrir_projeto">Abrir</button> ' +
					'<button class="btn" data-apagar="' + E(p.id) + '" data-ajuda="espaco.papelaria.apagar_projeto">Apagar</button></span></div>';
			}).join("") : "");
		var bu = document.getElementById("pkBusca");
		bu.oninput = function () { st.busca = bu.value; clearTimeout(st.relogioBusca); st.relogioBusca = setTimeout(function () { t1(); ligarBarra(); var n = document.getElementById("pkBusca"); n.focus(); n.setSelectionRange(n.value.length, n.value.length); }, 250); };
		el().querySelectorAll("[data-tema]").forEach(function (c) { c.onclick = function () { st.tema = c.dataset.tema; tela(); }; });
		document.getElementById("pkZero").onclick = function () { if (window.papelariaArtes) window.papelariaArtes(); };
		el().querySelectorAll("[data-kit]").forEach(function (c) {
			c.onclick = function () { var k = st.kits.filter(function (x) { return x.id == c.dataset.kit; })[0]; st.proj = novoProjeto(k); st.peca = 0; st.salvo = ""; ir(2); mudou(); };
		});
		el().querySelectorAll("[data-abrir]").forEach(function (c) {
			c.onclick = function () {
				Filuna.api("GET", "/papelaria/projetos/" + c.dataset.abrir).then(function (r) {
					var p = r.projeto.dados; p.id = r.projeto.id; p.nome = r.projeto.nome;
					if (!kitDe(p)) { st.erro = "Esse projeto usa um kit que não existe mais."; tela(); return; }
					st.proj = p; st.peca = 0; st.salvo = "Salvo"; ir(2);
				}, falha);
			};
		});
		el().querySelectorAll("[data-apagar]").forEach(function (c) {
			c.onclick = function () {
				if (c.dataset.certeza != "1") { c.dataset.certeza = "1"; c.textContent = "Toque de novo para apagar"; return; }
				Filuna.api("DELETE", "/papelaria/projetos/" + c.dataset.apagar).then(function () { st.projetos = st.projetos.filter(function (p) { return p.id != c.dataset.apagar; }); tela(); }, falha);
			};
		});
	}

	// ---- 2 Personalizar
	function errosDoProjeto(proj, kit) {
		var n = 0; kit.pecas.forEach(function (p, i) { n += Object.keys(validar(p, proj.pecas[i].valores)).length + (validarLista(p, proj.pecas[i]) ? 1 : 0); }); return n;
	}
	function t2() {
		var p = st.proj, kit = kitDe(p), peca = kit.pecas[st.peca], item = p.pecas[st.peca], er = validar(peca, item.valores), erLista = validarLista(peca, item);
		el().innerHTML = cabeca("Troque os textos e as cores. O que você muda aqui vale para todas as peças do kit.") +
			'<div class="pk-cols"><div class="pk-lista">' + kit.pecas.map(function (q, i) {
				return '<button class="pk-mini' + (i == st.peca ? " on" : "") + '" data-peca="' + i + '" data-ajuda="espaco.papelaria.peca">' +
					pintar(q.svg, p.paleta, p.pecas[i].valores, "arte").replace(/width="[\d.]+mm" height="[\d.]+mm"/, "") + "<span>" + E(q.nome) + "</span></button>";
			}).join("") + '</div><div class="pk-palco" id="pkPalco">' + pintar(peca.svg, p.paleta, item.valores, "arte").replace(/width="[\d.]+mm" height="[\d.]+mm"/, 'style="width:min(100%,' + Math.round(peca.largura_mm * 4.2) + 'px)"') + "</div>" +
			'<div class="pk-lado"><div class="campo"><label>Nome do projeto</label><input id="pkNome" maxlength="80" value="' + E(p.nome) + '" data-ajuda="espaco.papelaria.nome_projeto"></div>' +
			peca.campos.map(function (c) {
				return '<div class="campo pk-campo' + (er[c.id] ? " ruim" : "") + '"><label>' + E(c.rotulo) + " (até " + c.max + ')</label><input data-campo="' + E(c.id) + '" maxlength="' + (c.max + 20) + '" value="' + E(item.valores[c.id]) + '" data-ajuda="espaco.papelaria.campo">' +
					(er[c.id] ? "<small>" + E(er[c.id]) + "</small>" : "") + "</div>";
			}).join("") +
			'<div class="campo"><label>Quantidade desta peça</label><input type="number" id="pkQtd" min="1" max="2000" value="' + quantos(item) + '"' + (temLista(item) ? " disabled" : "") + ' data-ajuda="espaco.papelaria.quantidade"></div>' +
			'<div><div class="lbl">Cores</div><div class="pk-cores" style="margin-top:8px">' + PALETAS.map(function (c, i) {
				var on = c[0].toLowerCase() == p.paleta.principal.toLowerCase() && c[1].toLowerCase() == p.paleta.apoio.toLowerCase();
				return '<button class="pk-cor' + (on ? " on" : "") + '" style="--a:' + c[0] + ";--b:" + c[1] + '" data-paleta="' + i + '" aria-label="Paleta ' + (i + 1) + '" data-ajuda="espaco.papelaria.paleta"></button>';
			}).join("") + '</div><div class="pk-cores" style="margin-top:10px"><label class="pk-nota">Principal <input type="color" id="pkC1" value="' + E(p.paleta.principal) + '" data-ajuda="espaco.papelaria.cor"></label>' +
			'<label class="pk-nota">Fundo <input type="color" id="pkC2" value="' + E(p.paleta.apoio) + '" data-ajuda="espaco.papelaria.cor"></label>' +
			'<label class="pk-nota">Texto <input type="color" id="pkC3" value="' + E(p.paleta.detalhe) + '" data-ajuda="espaco.papelaria.cor"></label></div>' +
			'<p class="pk-nota">A cor da tela pode sair um pouco diferente no papel. Imprima a folha de teste antes de fazer tudo.</p></div>' +
			'<div class="campo"><label>Uma cópia diferente para cada</label><select id="pkListaCampo" data-ajuda="espaco.papelaria.lista_campo"><option value="">Todas as cópias iguais</option>' +
				peca.campos.map(function (c) { return '<option value="' + E(c.id) + '"' + (item.lista && item.lista.campo == c.id ? " selected" : "") + ">" + E(c.rotulo) + "</option>"; }).join("") + "</select></div>" +
			(item.lista && item.lista.campo ? '<div class="campo pk-campo' + (erLista ? " ruim" : "") + '"><label>Um por linha (convidados, números, produtos)</label><textarea class="pk-texto" id="pkLista" data-ajuda="espaco.papelaria.lista">' + E((item.lista.valores || []).join("\n")) + "</textarea>" +
				(erLista ? "<small>" + E(erLista) + "</small>" : temLista(item) ? '<span class="pk-nota">' + item.lista.valores.length + " cópias, uma para cada linha.</span>" : "") + "</div>" : "") +
			"</div></div>" +
			'<div class="pk-rodape"><button class="btn" id="pkVoltar" data-ajuda="espaco.papelaria.voltar">Voltar aos kits</button>' +
			'<button class="btn primario" id="pkIr"' + (errosDoProjeto(p, kit) ? " disabled" : "") + ' data-ajuda="espaco.papelaria.montar">Montar as folhas</button></div>';
		el().querySelectorAll("[data-peca]").forEach(function (b) { b.onclick = function () { st.peca = +b.dataset.peca; tela(); }; });
		el().querySelectorAll("input[data-campo]").forEach(function (inp) {
			inp.oninput = function () {
				espalhar(p, inp.dataset.campo, inp.value); mudou();
				document.getElementById("pkPalco").innerHTML = pintar(peca.svg, p.paleta, item.valores, "arte").replace(/width="[\d.]+mm" height="[\d.]+mm"/, 'style="width:min(100%,' + Math.round(peca.largura_mm * 4.2) + 'px)"');
				ajustar(document.getElementById("pkPalco"));
			};
			inp.onchange = function () { var c = inp.dataset.campo; if (apertado) return telaDepois(); tela(); var n = el().querySelector('input[data-campo="' + c + '"]'); if (n) n.focus(); };
		});
		document.getElementById("pkNome").onchange = function (e) { p.nome = e.target.value.trim() || kit.nome; mudou(); telaDepois(); };
		document.getElementById("pkQtd").onchange = function (e) { item.quantidade = Math.min(2000, Math.max(1, parseInt(e.target.value, 10) || 1)); mudou(); telaDepois(); };
		el().querySelectorAll("[data-paleta]").forEach(function (b) { b.onclick = function () { var c = PALETAS[+b.dataset.paleta]; p.paleta = { principal: c[0], apoio: c[1], detalhe: c[2] }; mudou(); tela(); }; });
		[["pkC1", "principal"], ["pkC2", "apoio"], ["pkC3", "detalhe"]].forEach(function (x) { document.getElementById(x[0]).onchange = function (e) { p.paleta[x[1]] = e.target.value; mudou(); telaDepois(); }; });
		document.getElementById("pkListaCampo").onchange = function (e) { item.lista = e.target.value ? { campo: e.target.value, valores: (item.lista && item.lista.valores) || [] } : null; mudou(); telaDepois(); };
		var nm = document.getElementById("pkLista");
		if (nm) nm.onchange = function () { item.lista.valores = nm.value.split(/\r?\n/).map(function (x) { return x.trim(); }).filter(Boolean).slice(0, 500); mudou(); telaDepois(); };
		document.getElementById("pkVoltar").onclick = voltarAosKits;
		document.getElementById("pkIr").onclick = function () { st.folhaVista = 0; ir(3); };
	}

	// ---- 3 Folhas
	function todasAsFolhas(p, kit) { var t = []; kit.pecas.forEach(function (_, i) { folhasDaPeca(p, kit, i).folhas.forEach(function (f) { t.push(f); }); }); return t; }
	function t3() {
		var p = st.proj, kit = kitDe(p), r = resumo(p, kit), folhas = todasAsFolhas(p, kit), f = folhas[Math.min(st.folhaVista, folhas.length - 1)];
		el().innerHTML = cabeca("O Filuna encaixou as peças no papel. Confira e siga para produzir.") +
			(r.naoCabe.length ? '<div class="erro">' + E(r.naoCabe.join(", ")) + ": não cabe nesta folha. Escolha um papel maior.</div>" : "") +
			'<div class="pk-cols"><div class="pk-lista">' + folhas.map(function (x, i) {
				return '<button class="pk-mini' + (x === f ? " on" : "") + '" data-folha="' + i + '" data-ajuda="espaco.papelaria.folha_mini">' + x.arte.replace(/width="[\d.]+mm" height="[\d.]+mm"/, "") +
					"<span>Folha " + (i + 1) + "</span></button>";
			}).join("") + '</div><div class="pk-palco">' + (f ? f.arte.replace(/width="[\d.]+mm" height="[\d.]+mm"/, "") : '<div class="pp-vazio">Nenhuma folha.</div>') + "</div>" +
			'<div class="pk-lado"><div class="campo"><label>Papel</label><select id="pkPapel" data-ajuda="espaco.papelaria.papel">' + Object.keys(FOLHAS).map(function (k) { return "<option" + (k == p.folha ? " selected" : "") + ">" + k + "</option>"; }).join("") + "</select></div>" +
			'<div class="pk-conta"><span>Peças</span><b>' + r.pecas + "</b><span>Folhas</span><b>" + r.folhas + "</b>" + (f ? "<span>Nesta folha</span><b>" + f.copias + " × " + E(kit.pecas[f.peca].nome) + "</b><span>Aproveitamento</span><b>" + f.m.aproveitamento + "%</b>" : "") + "</div>" +
			'<label class="pp-chk"><input type="checkbox" id="pkGuia"' + (p.guia === false ? "" : " checked") + ' data-ajuda="espaco.papelaria.guia"> Imprimir a linha de corte (para cortar na tesoura)</label>' +
			'<button class="btn" id="pkTeste"' + (f ? "" : " disabled") + ' data-ajuda="espaco.papelaria.teste">Imprimir folha de teste</button>' +
			'<p class="pk-nota">Na janela da impressora, deixe a escala em 100% (tamanho real), sem “ajustar à página”.</p></div></div>' +
			'<div class="pk-rodape"><button class="btn" id="pkVoltar" data-ajuda="espaco.papelaria.voltar_passo">Voltar</button>' +
			'<button class="btn primario" id="pkIr"' + (r.naoCabe.length || !folhas.length ? " disabled" : "") + ' data-ajuda="espaco.papelaria.produzir">Produzir</button></div>';
		el().querySelectorAll("[data-folha]").forEach(function (b) { b.onclick = function () { st.folhaVista = +b.dataset.folha; tela(); }; });
		document.getElementById("pkPapel").onchange = function (e) { p.folha = e.target.value; p.feito = {}; st.folhaVista = 0; mudou(); tela(); };
		document.getElementById("pkGuia").onchange = function (e) { p.guia = e.target.checked; mudou(); tela(); };
		document.getElementById("pkTeste").onclick = function () { imprimir(f); };
		document.getElementById("pkVoltar").onclick = function () { ir(2); };
		document.getElementById("pkIr").onclick = function () { ir(4); };
	}

	function imprimir(f) {
		var q = document.createElement("iframe");
		q.style.cssText = "position:fixed;width:0;height:0;border:0;right:0;bottom:0";
		document.body.appendChild(q);
		var d = q.contentWindow.document;
		d.open();
		d.write('<!doctype html><html><head><meta charset="utf-8"><style>@page{size:' + f.m.larg + "mm " + f.m.alt + "mm;margin:0}html,body{margin:0;padding:0}svg{display:block}</style></head><body>" + f.arte + "</body></html>");
		d.close();
		setTimeout(function () { ajustar(d.body); q.contentWindow.focus(); q.contentWindow.print(); setTimeout(function () { q.remove(); }, 60000); }, 400);
	}
	function baixar(nome, texto) {
		var a = document.createElement("a");
		a.href = "data:image/svg+xml;charset=utf-8," + encodeURIComponent(texto); a.download = nome;
		document.body.appendChild(a); a.click(); a.remove();
	}

	// ---- 4 Produzir
	function t4() {
		var p = st.proj, kit = kitDe(p), folhas = todasAsFolhas(p, kit), r = resumo(p, kit);
		var prox = -1; folhas.forEach(function (_, i) { if (prox < 0 && !p.feito["f" + i]) prox = i; });
		el().innerHTML = cabeca("Uma coisa de cada vez: imprima a folha, corte e marque como feita.") +
			'<div class="pk-agora">' + (prox < 0 ? "<b>Tudo impresso.</b> Confira as peças e siga para entregar." :
				"<b>Agora:</b> ponha papel " + E(p.folha) + " na impressora e imprima a folha " + (prox + 1) + " (" + folhas[prox].copias + " × " + E(kit.pecas[folhas[prox].peca].nome) + ").") + "</div>" +
			folhas.map(function (f, i) {
				var ok = !!p.feito["f" + i];
				return '<div class="pk-trab' + (ok ? " feito" : "") + '"><i>' + (ok ? "✓" : i + 1) + "</i><div><b>Folha " + (i + 1) + "</b><div class=\"pk-nota\">" + f.copias + " × " + E(kit.pecas[f.peca].nome) + "</div></div>" +
					'<span><button class="btn' + (i == prox ? " primario" : "") + '" data-imp="' + i + '" data-ajuda="espaco.papelaria.imprimir_folha">Imprimir a 100%</button> ' +
					(kit.pecas[f.peca].tem_corte ? '<button class="btn" data-corte="' + i + '" data-ajuda="espaco.papelaria.arquivo_corte">Arquivo de corte</button>' : "") + "</span>" +
					'<label class="pp-chk"><input type="checkbox" data-feito="' + i + '"' + (ok ? " checked" : "") + ' data-ajuda="espaco.papelaria.feito"> Feita</label></div>';
			}).join("") +
			'<div class="pk-conta" style="margin-top:16px"><span>Folhas de papel</span><b>' + r.folhas + "</b><span>Custo do papel por folha</span><b><input type=\"number\" id=\"pkCusto\" min=\"0\" step=\"0.05\" value=\"" + (p.custoFolha || 0) + '" style="width:90px" data-ajuda="espaco.papelaria.custo_folha"></b>' +
			"<span>Custo do papel</span><b>" + dinheiro(r.custo) + "</b></div>" +
			'<p class="pk-nota">O arquivo de corte tem só o contorno das peças, na mesma posição da folha impressa. Abra no programa da sua cortadora.</p>' +
			'<div class="pk-rodape"><button class="btn" id="pkVoltar" data-ajuda="espaco.papelaria.voltar_passo">Voltar</button>' +
			'<button class="btn' + (prox < 0 ? " primario" : "") + '" id="pkIr" data-ajuda="espaco.papelaria.entregar">Entregar</button></div>';
		el().querySelectorAll("[data-imp]").forEach(function (b) { b.onclick = function () { imprimir(folhas[+b.dataset.imp]); }; });
		el().querySelectorAll("[data-corte]").forEach(function (b) { b.onclick = function () { baixar("filuna-corte-folha-" + (+b.dataset.corte + 1) + ".svg", folhas[+b.dataset.corte].corte); }; });
		el().querySelectorAll("[data-feito]").forEach(function (c) { c.onchange = function () { p.feito["f" + c.dataset.feito] = c.checked; mudou(); tela(); }; });
		document.getElementById("pkCusto").onchange = function (e) { p.custoFolha = Math.max(0, parseFloat(e.target.value) || 0); mudou(); tela(); };
		document.getElementById("pkVoltar").onclick = function () { ir(3); };
		document.getElementById("pkIr").onclick = function () { ir(5); };
	}
	function dinheiro(v) { return window.Filuna && Filuna.dinheiro ? Filuna.dinheiro(v) : "R$ " + (Math.round(v * 100) / 100).toFixed(2).replace(".", ","); }

	// ---- 5 Entregar
	function legenda(p, kit) {
		return "Kit " + p.nome + " pronto! " + kit.pecas.map(function (q, i) { return quantos(p.pecas[i]) + " " + q.nome.toLowerCase(); }).join(", ") +
			". Feito sob medida, com os nomes e as cores que você escolher. Chame no direct para encomendar o seu.";
	}
	function t5() {
		var p = st.proj, kit = kitDe(p), r = resumo(p, kit), sobra = Math.round(((p.preco || 0) - r.custo) * 100) / 100;
		var orcamento = function () { return "Orçamento: " + p.nome + "\n" + kit.pecas.map(function (q, i) { return "- " + quantos(p.pecas[i]) + " × " + q.nome; }).join("\n") +
			"\nTotal: " + dinheiro(p.preco || 0) + (p.entrega ? "\nEntrega: " + p.entrega : ""); };
		el().innerHTML = cabeca("Confira, mande o orçamento e divulgue o kit pronto.") +
			'<div class="pk-cols" style="grid-template-columns:minmax(0,1fr) 320px"><div class="pk-lado">' +
			'<div class="campo"><label>Legenda pronta para postar</label><textarea class="pk-texto" id="pkLeg" data-ajuda="espaco.papelaria.legenda">' + E(legenda(p, kit)) + "</textarea></div>" +
			'<button class="btn" id="pkCopLeg" data-ajuda="espaco.papelaria.copiar_legenda">Copiar a legenda</button>' +
			'<div class="lbl" style="margin-top:8px">Antes de entregar</div>' +
			["Os nomes estão escritos certo", "As cores ficaram como combinado", "Todas as peças foram cortadas", "A quantidade bate com o pedido"].map(function (t, i) {
				return '<label class="pp-chk"><input type="checkbox" data-conf="' + i + '"' + (p.feito["c" + i] ? " checked" : "") + ' data-ajuda="espaco.papelaria.conferir"> ' + E(t) + "</label>";
			}).join("") + "</div>" +
			'<div class="pk-lado"><div class="pk-conta">' + kit.pecas.map(function (q, i) { return "<span>" + E(q.nome) + "</span><b>" + quantos(p.pecas[i]) + "</b>"; }).join("") +
			"<span>Custo do papel</span><b>" + dinheiro(r.custo) + "</b><span>Sobra</span><b>" + dinheiro(sobra) + "</b></div>" +
			'<div class="campo"><label>Preço para o cliente</label><input type="number" id="pkPreco" min="0" step="0.5" value="' + (p.preco || 0) + '" data-ajuda="espaco.papelaria.preco"></div>' +
			'<div class="campo"><label>Data de entrega</label><input id="pkEntrega" maxlength="40" value="' + E(p.entrega || "") + '" placeholder="ex.: sexta, 12/03" data-ajuda="espaco.papelaria.data_entrega"></div>' +
			'<button class="btn primario" id="pkCopOrc" data-ajuda="espaco.papelaria.copiar_orcamento">Copiar o orçamento para o WhatsApp</button>' +
			'<div class="pk-nota" id="pkAviso"></div></div></div>' +
			'<div class="pk-rodape"><button class="btn" id="pkVoltar" data-ajuda="espaco.papelaria.voltar_passo">Voltar</button>' +
			'<button class="btn" id="pkFim" data-ajuda="espaco.papelaria.novo_kit">Fazer outro kit</button></div>';
		function copiar(texto, msg) {
			var ok = function () { document.getElementById("pkAviso").textContent = msg; };
			if (navigator.clipboard && navigator.clipboard.writeText) navigator.clipboard.writeText(texto).then(ok, function () { document.getElementById("pkAviso").textContent = "Não consegui copiar. Selecione o texto e copie."; });
			else {   // sem a área de transferência: um campo à parte, para não mexer na legenda
				var t = document.createElement("textarea"); t.value = texto; t.style.cssText = "position:fixed;opacity:0"; document.body.appendChild(t); t.select();
				var foi = false; try { foi = document.execCommand("copy"); } catch (e) {}
				t.remove(); if (foi) ok(); else document.getElementById("pkAviso").textContent = "Não consegui copiar. Selecione o texto e copie.";
			}
		}
		document.getElementById("pkCopLeg").onclick = function () { copiar(document.getElementById("pkLeg").value, "Legenda copiada."); };
		document.getElementById("pkCopOrc").onclick = function () { p.entrega = document.getElementById("pkEntrega").value.trim(); copiar(orcamento(), "Orçamento copiado. Cole no WhatsApp do cliente."); };
		document.getElementById("pkPreco").onchange = function (e) { p.preco = Math.max(0, parseFloat(e.target.value) || 0); mudou(); tela(); };
		document.getElementById("pkEntrega").onchange = function (e) { p.entrega = e.target.value.trim(); mudou(); };
		el().querySelectorAll("[data-conf]").forEach(function (c) { c.onchange = function () { p.feito["c" + c.dataset.conf] = c.checked; mudou(); }; });
		document.getElementById("pkVoltar").onclick = function () { ir(4); };
		document.getElementById("pkFim").onclick = voltarAosKits;
	}

	if (typeof window != "undefined") window.papelariaKits = { tela: tela, estado: st };
	if (typeof module != "undefined") module.exports = { pintar: pintar, validar: validar, validarLista: validarLista, quantos: quantos, encaixe: encaixe, svgFolha: svgFolha, folhasDaPeca: folhasDaPeca, novoProjeto: novoProjeto, espalhar: espalhar, resumo: resumo, legenda: legenda, FOLHAS: FOLHAS };
})();
