// Filuna Gráfica e Papelaria — fase 1 (2.5.116). Estudo: gaveta-laser-cnc-grafica/grafica-e-papelaria (18/12/2026).
// Minhas artes (do cliente, da IA dele pelo conector Filuna ou trazidas do Canva) e a folha: várias cópias da arte numa
// folha A4/A3/Carta/Ofício, com sangria, espaço entre as peças e marca de corte, impressa SEMPRE a 100% (regra do motor:
// nunca "ajustar à página"; nada impresso na zona das marcas; folga ≥ 2 × sangria + 1 mm).
// Usa as funções de meu-espaco.html: el(), titulo(), E, precisaConta(), falha().
(function () {
	"use strict";
	var FOLHAS = { A4: [210, 297], A3: [297, 420], Carta: [215.9, 279.4], "Ofício": [215.9, 355.6] };
	var ps = { artes: null, arte: null, folha: "A4", largura: 0, sangria: 2, margem: 6, marcas: true, msg: "", erro: "" };

	// ---- conta das cópias (exportada para o teste) ----
	function montarFolha(folha, lw, lh, sangria, margem, espacoMin) {
		var f = FOLHAS[folha] || FOLHAS.A4, melhor = null;
		[[f[0], f[1]], [f[1], f[0]]].forEach(function (dim, girada) {
			var gap = Math.max(espacoMin || 0, 2 * sangria + 1), uw = dim[0] - 2 * margem, uh = dim[1] - 2 * margem;
			var cw = lw + 2 * sangria, ch = lh + 2 * sangria;
			var col = Math.max(0, Math.floor((uw + gap) / (cw + gap))), lin = Math.max(0, Math.floor((uh + gap) / (ch + gap)));
			if (!melhor || col * lin > melhor.total)
				melhor = { total: col * lin, colunas: col, linhas: lin, larg: dim[0], alt: dim[1], deitada: !!girada, espaco: gap,
					x0: margem + (uw - (col * cw + (col - 1) * gap)) / 2, y0: margem + (uh - (lin * ch + (lin - 1) * gap)) / 2, cw: cw, ch: ch };
		});
		return melhor;
	}

	// A folha em SVG, em milímetros de verdade (a mesma serve para a prévia e para a impressão).
	function svgFolha(m, arte, lw, lh, sangria, marcas) {
		var s = '<svg xmlns="http://www.w3.org/2000/svg" width="' + m.larg + 'mm" height="' + m.alt + 'mm" viewBox="0 0 ' + m.larg + " " + m.alt + '">' +
			'<rect width="100%" height="100%" fill="#fff"/>';
		for (var j = 0; j < m.linhas; j++) for (var i = 0; i < m.colunas; i++) {
			var x = m.x0 + i * (m.cw + m.espaco), y = m.y0 + j * (m.ch + m.espaco);
			// a arte cobre a sangria (passa do corte), para não sobrar fio branco se o corte desviar um pouco
			s += '<image href="' + E(arte.url) + '" x="' + x.toFixed(2) + '" y="' + y.toFixed(2) + '" width="' + m.cw.toFixed(2) + '" height="' + m.ch.toFixed(2) + '" preserveAspectRatio="xMidYMid slice"/>';
			if (marcas) {
				var cx = x + sangria, cy = y + sangria, L = Math.max(0.8, Math.min(4, m.espaco / 2 - 0.3));   // a marca para no meio do vão: não encosta na da arte vizinha
				[[cx, cy], [cx + lw, cy], [cx, cy + lh], [cx + lw, cy + lh]].forEach(function (p, k) {
					var dx = k % 2 ? 1 : -1, dy = k < 2 ? -1 : 1;
					s += '<path d="M' + (p[0] + dx * sangria).toFixed(2) + " " + p[1].toFixed(2) + "h" + (dx * L).toFixed(2) + "M" + p[0].toFixed(2) + " " + (p[1] + dy * sangria).toFixed(2) + "v" + (dy * L).toFixed(2) +
						'" stroke="#000" stroke-width="0.15" fill="none"/>';
				});
			}
		}
		return s + "</svg>";
	}

	function lerArtes() {
		return Filuna.api("GET", "/papelaria/artes").then(function (r) { ps.artes = r.artes || []; }, function (e) { ps.artes = []; ps.erro = e.erro || "Não foi possível ler suas artes."; });
	}

	function tela() {
		if (window.precisaConta && precisaConta("Entre na sua conta Filuna para usar a Gráfica e Papelaria.")) return;
		if (ps.artes == null) { el().innerHTML = titulo("Gráfica e Papelaria", "Suas artes, impressas do jeito certo", "") + '<div class="carregando">Carregando…</div>'; lerArtes().then(tela); return; }
		var h = titulo("Gráfica e Papelaria", "Suas artes, impressas do jeito certo", "Traga a arte, escolha quantas cabem na folha e imprima a 100%, com sangria e marca de corte.") +
			(ps.erro ? '<div class="erro">' + E(ps.erro) + "</div>" : "") + (ps.msg ? '<div class="pp-ok">' + E(ps.msg) + "</div>" : "") +
			(window.papelariaKits ? '<button class="btn" id="ppKits" data-ajuda="espaco.papelaria.kits" style="margin-top:14px">Kits prontos</button>' : "") +
			'<div class="pp-acoes">' +
			'<label class="pp-acao" data-ajuda="espaco.papelaria.trazer"><span class="pp-ic">' + IC.subir + '</span><b>Trazer uma arte</b><span>PNG, JPG ou SVG. Do Canva, baixe em PNG.</span><input type="file" id="ppArq" accept=".png,.jpg,.jpeg,.svg,image/png,image/jpeg,image/svg+xml" hidden></label>' +
			'<button class="pp-acao" id="ppCanva" data-ajuda="espaco.papelaria.canva"><span class="pp-ic">' + IC.canva + '</span><b>Criar no Canva</b><span>Abre o Canva. Use Tamanho personalizado em mm e baixe em PNG.</span></button>' +
			'<button class="pp-acao" id="ppIa" data-ajuda="espaco.papelaria.ia"><span class="pp-ic">' + IC.ia + '</span><b>Pedir à sua IA</b><span>Claude, ChatGPT ou Muse ligados ao Filuna criam a arte e salvam aqui.</span></button></div>' +
			'<div class="pp-como" id="ppComo" hidden></div>' +
			(ps.pendente ? '<div class="pp-medida"><span class="pp-mini" style="background-image:url(' + ps.pendente.url + ')"></span><div><b>' + E(ps.pendente.nome) +
				'</b><span>Qual a largura da peça impressa?</span></div><div class="campo"><label>Largura (mm)</label><input type="number" id="ppNovaL" min="5" max="420" step="0.5" value="50"></div>' +
				'<button class="btn primario" id="ppGuardar" data-ajuda="espaco.papelaria.guardar">Guardar a arte</button><button class="btn" id="ppCancelar" data-ajuda="espaco.papelaria.cancelar">Cancelar</button></div>' : "") +
			'<h3 class="pp-h">Minhas artes</h3>' +
			(ps.artes.length ? '<div class="pp-grade">' + ps.artes.map(function (a) {
				return '<button class="pp-arte' + (ps.arte && ps.arte.id == a.id ? " on" : "") + '" data-arte="' + E(a.id) + '" data-ajuda="espaco.papelaria.arte"><span class="pp-mini" data-mini="' + E(a.id) + '"></span><b>' + E(a.nome) + '</b><span class="pp-med">' + fmt(a.largura_mm) + " × " + fmt(a.altura_mm) + ' mm</span><span class="pp-org">' +
					E({ ia: "feita pela IA", upload: "trazida por você", modelo: "modelo Filuna" }[a.origem] || a.origem) + "</span></button>";
			}).join("") + "</div>" : '<div class="pp-vazio">Nenhuma arte ainda. Traga uma arte, crie no Canva ou peça à sua IA.</div>') +
			'<div id="ppFolha"></div>';
		el().innerHTML = h;
		el().querySelectorAll("[data-mini]").forEach(function (m) {
			Filuna.api("GET", "/papelaria/artes/" + m.dataset.mini + "?json=1").then(function (a) { m.style.backgroundImage = "url(" + a.url + ")"; }, function () {});
		});
		el().querySelectorAll("[data-arte]").forEach(function (b) { b.onclick = function () { escolher(b.dataset.arte); }; });
		var vk = document.getElementById("ppKits"); if (vk) vk.onclick = function () { ps.zero = false; window.papelaria(); };
		document.getElementById("ppArq").onchange = function (ev) { trazer(ev.target.files[0]); };
		document.getElementById("ppCanva").onclick = function () { como("canva"); Filuna.abrirLink("https://www.canva.com/"); };
		document.getElementById("ppIa").onclick = function () { como("ia"); };
		var gd = document.getElementById("ppGuardar");
		if (gd) {
			document.getElementById("ppCancelar").onclick = function () { ps.pendente = null; tela(); };
			gd.onclick = function () {
				var p = ps.pendente, lw = parseFloat(document.getElementById("ppNovaL").value) || 0;
				if (!(lw >= 5 && lw <= 420)) { ps.erro = "Use uma largura de 5 a 420 mm."; tela(); return; }
				gd.disabled = true;
				Filuna.api("POST", "/papelaria/artes", { nome: p.nome, tipo: p.tipo, dados: p.dados, largura_mm: lw, altura_mm: Math.round(lw * p.proporcao * 10) / 10 }).then(function (x) {
					ps.pendente = null; ps.msg = "Arte guardada."; ps.artes = null; lerArtes().then(function () { escolher(x.arte.id); });
				}, function (e) { gd.disabled = false; ps.erro = e.erro || "Não foi possível guardar a arte."; tela(); });
			};
		}
		if (ps.arte) folha();
	}

	var COMO = {
		canva: ["No Canva, toque em Criar um design › Tamanho personalizado e escolha milímetros (mm).", "Use a medida da peça pronta (ex.: tag 50 × 70 mm).",
			"Quando terminar, toque em Compartilhar › Baixar › PNG.", "Volte aqui e toque em Trazer uma arte."],
		ia: ["Abra o Claude, o ChatGPT ou o Muse ligado à sua conta Filuna (Meu espaço › Plugins & Apps).", "Peça, por exemplo: “Crie uma tag de festa de dinossauro de 50 × 70 mm com o nome Theo e salve na minha papelaria do Filuna”.",
			"A arte aparece aqui em Minhas artes. Toque em Atualizar se não aparecer."]
	};
	function como(k) {
		var c = document.getElementById("ppComo");
		c.innerHTML = "<ol>" + COMO[k].map(function (x) { return "<li>" + E(x) + "</li>"; }).join("") + "</ol>" + (k == "ia" ? '<button class="btn" id="ppAtualizar" data-ajuda="espaco.papelaria.atualizar">Atualizar</button>' : "");
		c.hidden = false;
		var at = document.getElementById("ppAtualizar"); if (at) at.onclick = function () { ps.artes = null; tela(); };
	}

	function trazer(arq) {
		if (!arq) return;
		var tipo = /svg/i.test(arq.type) || /\.svg$/i.test(arq.name) ? "svg" : /png/i.test(arq.type) ? "png" : "jpg";
		var r = new FileReader();
		r.onload = function () {
			var url = r.result, img = new Image();
			img.onload = function () {
				ps.pendente = { nome: arq.name.replace(/\.[a-z]+$/i, ""), tipo: tipo, dados: String(url).split(",")[1], url: url,
					proporcao: (img.naturalHeight || 1) / (img.naturalWidth || 1) };
				ps.erro = ""; ps.msg = ""; tela();
			};
			img.onerror = function () { ps.erro = "Não consegui ler essa imagem."; tela(); };
			img.src = url;
		};
		r.readAsDataURL(arq);
	}

	function escolher(id) {
		Filuna.api("GET", "/papelaria/artes/" + id + "?json=1").then(function (a) {
			ps.arte = a; ps.largura = a.largura_mm; ps.erro = ""; tela();
		}, function (e) { ps.erro = e.erro || "Não consegui abrir a arte."; tela(); });
	}

	function folha() {
		var a = ps.arte; if (!a || !a.url) return;
		var lw = ps.largura || a.largura_mm, lh = Math.round(lw * a.altura_mm / a.largura_mm * 10) / 10;
		var m = montarFolha(ps.folha, lw, lh, ps.sangria, ps.margem);
		var alvo = document.getElementById("ppFolha");
		alvo.innerHTML = '<div class="pp-folha"><div class="pp-prev">' + svgFolha(m, a, lw, lh, ps.sangria, ps.marcas).replace(/width="[\d.]+mm" height="[\d.]+mm"/, "") + "</div>" +
			'<div class="pp-lado"><h3 class="pp-h" style="margin-top:0">' + E(a.nome) + '</h3>' +
			'<div class="campo"><label>Folha</label><select id="ppF" data-ajuda="espaco.papelaria.folha">' + Object.keys(FOLHAS).map(function (k) { return "<option" + (k == ps.folha ? " selected" : "") + ">" + k + "</option>"; }).join("") + "</select></div>" +
			'<div class="campo"><label>Largura da peça (mm)</label><input type="number" id="ppL" min="5" max="420" step="0.5" value="' + lw + '" data-ajuda="espaco.papelaria.largura"></div>' +
			'<div class="campo"><label>Sangria (mm)</label><input type="number" id="ppS" min="0" max="5" step="0.5" value="' + ps.sangria + '" data-ajuda="espaco.papelaria.sangria"></div>' +
			'<label class="pp-chk"><input type="checkbox" id="ppM"' + (ps.marcas ? " checked" : "") + ' data-ajuda="espaco.papelaria.marcas"> Marcas de corte</label>' +
			'<div class="pp-conta"><b>' + m.total + "</b> <span>" + (m.total == 1 ? "peça por folha" : "peças por folha") + '</span><span class="pp-med">' + fmt(lw) + " × " + fmt(lh) + " mm</span>" +
				(m.deitada ? "<span>(folha deitada)</span>" : "") + "</div>" +
			(m.total ? "" : '<div class="erro">A peça não cabe nesta folha. Diminua a largura ou escolha uma folha maior.</div>') +
			'<button class="btn primario" id="ppImp"' + (m.total ? "" : " disabled") + ' data-ajuda="espaco.papelaria.imprimir">Imprimir a 100%</button>' +
			'<p class="ajuda">Na janela da impressora, deixe a escala em 100% (tamanho real), sem “ajustar à página”.</p>' +
			'<button class="btn" id="ppApagar" data-ajuda="espaco.papelaria.apagar">Apagar esta arte</button></div></div>';
		document.getElementById("ppF").onchange = function (e) { ps.folha = e.target.value; folha(); };
		document.getElementById("ppL").onchange = function (e) { ps.largura = Math.min(420, Math.max(5, parseFloat(e.target.value) || lw)); folha(); };
		document.getElementById("ppS").onchange = function (e) { ps.sangria = Math.min(5, Math.max(0, parseFloat(e.target.value) || 0)); folha(); };
		document.getElementById("ppM").onchange = function (e) { ps.marcas = e.target.checked; folha(); };
		document.getElementById("ppImp").onclick = function () { imprimir(svgFolha(m, a, lw, lh, ps.sangria, ps.marcas), m); };
		document.getElementById("ppApagar").onclick = function () {
			var b = this;
			if (b.dataset.certeza != "1") { b.dataset.certeza = "1"; b.textContent = "Toque de novo para apagar"; return; }
			Filuna.api("DELETE", "/papelaria/artes/" + a.id).then(function () { ps.arte = null; ps.artes = null; ps.msg = "Arte apagada."; tela(); }, falha);
		};
	}

	// Impressão a 100%: a folha vai sozinha para uma moldura com @page do tamanho do papel, sem margem do navegador.
	function imprimir(svg, m) {
		var f = document.createElement("iframe");
		f.style.cssText = "position:fixed;width:0;height:0;border:0;right:0;bottom:0";
		document.body.appendChild(f);
		var d = f.contentWindow.document;
		d.open();
		d.write('<!doctype html><html><head><meta charset="utf-8"><style>@page{size:' + m.larg + "mm " + m.alt + "mm;margin:0}html,body{margin:0;padding:0}svg{display:block}</style></head><body>" + svg + "</body></html>");
		d.close();
		setTimeout(function () { f.contentWindow.focus(); f.contentWindow.print(); setTimeout(function () { f.remove(); }, 60000); }, 400);
	}

	function fmt(n) { return String(Math.round(n * 10) / 10).replace(".", ","); }
	var IC = {
		subir: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><path d="M12 16V4M7 9l5-5 5 5M4 16v3a1 1 0 0 0 1 1h14a1 1 0 0 0 1-1v-3"/></svg>',
		canva: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><circle cx="12" cy="12" r="8.5"/><path d="M15.5 9.2a4 4 0 1 0 0 5.6"/></svg>',
		ia: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M12 3l1.8 4.7L18.5 9.5l-4.7 1.8L12 16l-1.8-4.7L5.5 9.5l4.7-1.8z"/><path d="M19 15l.8 2.2 2.2.8-2.2.8L19 21l-.8-2.2L16 18l2.2-.8z"/></svg>'
	};

	// 2.5.120: a seção abre nos kits prontos (papelaria-kits.js); Minhas artes é o caminho do "Começar do zero".
	window.papelariaArtes = function () { ps.zero = true; tela(); };
	window.papelaria = function () { if (window.papelariaKits && !ps.zero) window.papelariaKits.tela(); else tela(); };
	if (typeof module != "undefined") module.exports = { montarFolha: montarFolha, svgFolha: svgFolha };
})();
