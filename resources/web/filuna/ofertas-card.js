/* Filuna Slicer 2.5.109 — card de ofertas no canto das telas do Filuna (as que abrem com o menu do lado).
 * Nunca na Preparação (lá não há página web), nunca em cima de texto ou menu: o card só aparece quando o canto de baixo
 * está livre (confere o que há embaixo ao abrir, ao rolar e ao mudar o tamanho). Sem espaço, vira um botão pequeno no
 * canto; se nem ele cabe, some até o canto ficar livre. Clicar no botão abre o card (escolha do cliente). Um card só, uma oferta só, da mesma fonte das ofertas da IA (o site escolhe
 * pelo que serve na impressora e no estoque do cliente, com o cupom da loja). Fechar some por 24 h em todas as telas;
 * "Não mostrar ofertas" desliga a preferência "Mostrar ofertas de filamentos e peças" (Preferências do programa). */
(function () {
	"use strict";
	if (!window.Filuna || window.FilunaOfertasCard) return;
	var CHAVE_FECHADO = "ofertas.card.fechado_em", DIA = 24 * 3600 * 1000, card = null, espaco = null, pilula = null, aberto = false, ouvindo = false;

	function esc(s) { return Filuna.esc ? Filuna.esc(s) : String(s == null ? "" : s).replace(/[&<>"']/g, function (c) { return "&#" + c.charCodeAt(0) + ";"; }); }
	function ler(k) { return Filuna.nativo("armazem.ler", { chave: k }).then(function (r) { return r && r.valor; }).catch(function () { return null; }); }
	function gravar(k, v) { return Filuna.nativo("armazem.gravar", { chave: k, valor: v }).catch(function () {}); }

	function estilo() {
		if (document.getElementById("fl-of-estilo")) return;
		var s = document.createElement("style");
		s.id = "fl-of-estilo";
		s.textContent =
			".fl-of{position:fixed;right:18px;bottom:18px;width:290px;background:#fff;border-radius:14px;box-shadow:0 6px 24px rgba(0,0,0,.16);" +
			"padding:14px 14px 12px;font:13px/1.4 system-ui,'Segoe UI',sans-serif;color:#1b1b1f;z-index:40;border:1px solid #f0e4ee}" +
			".fl-of h4{margin:0 26px 6px 0;font-size:12px;font-weight:600;color:#C2185B}" +
			".fl-of .t{font-weight:600;display:-webkit-box;-webkit-line-clamp:2;-webkit-box-orient:vertical;overflow:hidden}" +
			".fl-of .p{margin:6px 0 2px;font-size:15px;font-weight:700}.fl-of .m{color:#5b5b66;font-size:12px}" +
			".fl-of .cup{display:flex;align-items:center;gap:8px;margin:8px 0;padding:6px 8px;border:1px dashed #FF2E8A;border-radius:8px}" +
			".fl-of .cup b{letter-spacing:.04em}.fl-of .cup button{margin-left:auto}" +
			".fl-of button{font:inherit;cursor:pointer;border-radius:8px;border:1px solid #ddd;background:#fff;padding:5px 10px}" +
			".fl-of .ver{display:block;width:100%;margin-top:8px;background:#FF2E8A;color:#fff;border-color:#FF2E8A;font-weight:600;padding:8px}" +
			".fl-of .x{position:absolute;top:8px;right:8px;border:0;background:none;font-size:18px;line-height:1;padding:2px 6px;color:#777}" +
			".fl-of .nao{display:block;margin-top:8px;border:0;background:none;color:#777;font-size:12px;text-decoration:underline;padding:0}" +
			".fl-of-p{position:fixed;right:18px;bottom:18px;width:46px;height:46px;border-radius:50%;border:0;background:#FF2E8A;color:#fff;font:700 18px system-ui,sans-serif;" +
			"box-shadow:0 6px 18px rgba(255,46,138,.35);cursor:pointer;z-index:40}" +
			"@media (max-width:900px),(max-height:560px){.fl-of,.fl-of-p{display:none}}";
		document.head.appendChild(s);
	}

	// o que está embaixo de um ponto é "vazio"? (fundo da página ou contêiner grande sem texto próprio)
	function vazio(el) {
		if (!el || el === document.documentElement || el === document.body) return true;
		if ((card && card.contains(el)) || (pilula && pilula.contains(el))) return true;
		if (/^(img|button|input|select|textarea|svg|canvas|video|a|label|path|circle|rect|text|iframe)$/i.test(el.tagName)) return false;
		for (var n = el.firstChild; n; n = n.nextSibling) if (n.nodeType === 3 && n.nodeValue.trim()) return false;
		var r = el.getBoundingClientRect();
		if (r.width * r.height > window.innerWidth * window.innerHeight * 0.35) return true;   // contêiner da página
		var cs = getComputedStyle(el), bg = cs.backgroundColor;
		if (bg && bg !== "rgba(0, 0, 0, 0)" && bg !== "transparent") return false;          // cartão ou painel com fundo
		return !(parseFloat(cs.borderTopWidth) > 0 || parseFloat(cs.borderLeftWidth) > 0 || parseFloat(cs.borderBottomWidth) > 0);
	}
	function livre(r) {
		var xs = [r.left + 3, (r.left + r.right) / 2, r.right - 3], ys = [r.top + 3, (r.top + r.bottom) / 2, r.bottom - 3];
		for (var i = 0; i < 3; i++) for (var j = 0; j < 3; j++) if (!vazio(document.elementFromPoint(xs[i], ys[j]))) return false;
		return true;
	}
	function ajustar() {
		if (!card) return;
		if (aberto) { card.style.visibility = ""; if (pilula) pilula.style.visibility = "hidden"; return; }
		card.style.visibility = "hidden"; if (pilula) pilula.style.visibility = "hidden";
		if (card.offsetWidth && livre(card.getBoundingClientRect())) { card.style.visibility = ""; return; }
		if (pilula && pilula.offsetWidth && livre(pilula.getBoundingClientRect())) pilula.style.visibility = "";
	}
	var pendente = 0;
	function aoMudar() { if (pendente) return; pendente = setTimeout(function () { pendente = 0; ajustar(); }, 150); }

	function tirar() {
		if (card) { card.remove(); card = null; }
		if (pilula) { pilula.remove(); pilula = null; }
		aberto = false;
		if (espaco) { espaco.remove(); espaco = null; }
	}

	function mostrar(r) {
		var o = r && r.oferta;
		if (!o || !o.titulo || !o.link) return;
		estilo();
		tirar();
		var moeda = r.moeda == "USD" ? "US$" : "R$";
		// Expansão (§3.10): oferta em moeda nova (EUR, ARS...) sai no formato do país pela ponte; real e dólar como antes.
		var cod = String(r.moeda || "").toUpperCase(), F = window.Filuna;
		var preco = cod != "USD" && cod != "BRL" && F && F.moedaValida && F.moedaValida(cod) ? F.formatarMoeda(o.preco, cod, F.pais()) :
			moeda + " " + Number(o.preco || 0).toFixed(2).replace(".", ",");
		card = document.createElement("aside");
		card.className = "fl-of";
		card.setAttribute("role", "complementary");
		card.setAttribute("aria-label", "Oferta para você");
		card.innerHTML = "<button class=\"x\" data-ajuda=\"ofertas.fechar\" title=\"Fechar\" aria-label=\"Fechar\">×</button><h4>Oferta para você</h4>" +
			"<div class=\"t\">" + esc(o.titulo) + "</div>" +
			"<div class=\"p\">" + esc(preco) + "</div>" +
			"<div class=\"m\">" + esc(o.loja || "") + (o.por_que ? " · " + esc(o.por_que) : "") + "</div>" +
			(o.cupom ? "<div class=\"cup\"><span>Cupom <b>" + esc(o.cupom) + "</b></span><button class=\"cp\" data-ajuda=\"ofertas.copiar_cupom\">Copiar</button></div>" : "") +
			"<button class=\"ver\" data-ajuda=\"ofertas.ver\">Ver oferta</button><button class=\"nao\" data-ajuda=\"ofertas.nao_mostrar\">Não mostrar ofertas</button>";
		document.body.appendChild(card);
		// espaço no fim da página do tamanho do card: o card nunca fica em cima do último texto
		espaco = document.createElement("div");
		espaco.style.height = (card.offsetHeight + 30) + "px";
		espaco.setAttribute("aria-hidden", "true");
		document.body.appendChild(espaco);
		pilula = document.createElement("button");
		pilula.setAttribute("data-ajuda", "ofertas.abrir");
		pilula.className = "fl-of-p"; pilula.textContent = "%"; pilula.title = "Oferta para você"; pilula.setAttribute("aria-label", "Ver a oferta para você");
		pilula.style.visibility = "hidden";
		pilula.onclick = function () { aberto = true; ajustar(); };
		document.body.appendChild(pilula);
		if (!ouvindo) {
			ouvindo = true;
			document.addEventListener("scroll", aoMudar, true); window.addEventListener("resize", aoMudar);
			setInterval(ajustar, 2000);
		}
		ajustar();
		card.querySelector(".x").onclick = function () { gravar(CHAVE_FECHADO, String(Date.now())); tirar(); };
		card.querySelector(".ver").onclick = function () { Filuna.abrirLink ? Filuna.abrirLink(o.link) : window.open(o.link, "_blank"); };
		card.querySelector(".nao").onclick = function () {
			Filuna.nativo("config.gravar", { chave: "filuna_pref_ofertas_ativas", valor: "false" }).catch(function () {}).then(function () {
				if (Filuna.enviarPrefs) Filuna.enviarPrefs();
			});
			tirar();
		};
		var cp = card.querySelector(".cp");
		if (cp) cp.onclick = function () {
			var ok = function () { cp.textContent = "Copiado"; };
			var outro = function () {
				var t = document.createElement("textarea"); t.value = o.cupom; t.style.cssText = "position:fixed;opacity:0"; document.body.appendChild(t); t.select();
				var foi = false; try { foi = document.execCommand("copy"); } catch (e) {}
				t.remove(); if (foi) ok(); else cp.textContent = "Não copiou";
			};
			if (navigator.clipboard && navigator.clipboard.writeText) navigator.clipboard.writeText(o.cupom).then(ok, outro);
			else outro();
		};
	}

	function talvez() {
		if (!Filuna.temToken || !Filuna.temToken()) return;
		Promise.all([Filuna.nativo("config.ler", { chave: "filuna_pref_ofertas_ativas" }).catch(function () { return {}; }), ler(CHAVE_FECHADO)])
			.then(function (v) {
				var ativas = v[0] && v[0].valor, fechado = Number(v[1] || 0);
				if (ativas === "false" || ativas === "0") return;
				if (fechado && Date.now() - fechado < DIA) return;
				return Filuna.api("GET", "/ofertas/card").then(mostrar);
			}).catch(function () {});
	}

	window.FilunaOfertasCard = { atualizar: talvez, _mostrar: mostrar, _tirar: tirar };
	// a página lê a conta do programa sem pressa (Filuna.iniciar): espera o token aparecer, até 25 s
	function esperar(n) { if (Filuna.temToken && Filuna.temToken()) return talvez(); if (n > 0) setTimeout(function () { esperar(n - 1); }, 1000); }
	setTimeout(function () { esperar(22); }, 3000);
})();
