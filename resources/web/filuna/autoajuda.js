/* Autoajuda das telas Filuna: um componente só para todas as telas.
 * - Todo elemento com data-ajuda="<chave>" (menu, aba, botão, cartão de ação) mostra um cartão curto ao passar o
 *   mouse ou ao receber o foco do teclado: título e uma ou duas frases, no mesmo desenho do cartão do programa.
 * - Os textos ficam em autoajuda-textos.js, em português; o inglês e o espanhol vêm do dicionário das telas
 *   (i18n/en.json e i18n/es.json, com o português como chave), pelo FilunaI18n.t.
 * - Respeita a preferência "interface.autoajuda" (a mesma do rodapé e do programa). Desligada, não aparece nada e a
 *   dica de sempre (atributo title) continua como era. Ligada, a dica de sempre sai enquanto o cartão está na tela e
 *   volta quando ele some.
 * - O ponte.js carrega este arquivo sozinho; ele carrega autoajuda-textos.js e autoajuda.css da mesma pasta. */
(function () {
	if (window.FilunaAutoajuda) return;
	var ESPERA = 400;              // milissegundos parado sobre o elemento antes de mostrar
	var ligada = false, lida = false, cartao = null, alvo = null, relogio = null, tituloGuardado = null;
	var base = (function (s) { return s && s.src ? s.src.replace(/[^\/]*$/, "") : ""; })(document.currentScript);

	function textos() { return window.FILUNA_AUTOAJUDA || {}; }
	function tr(s) { return window.FilunaI18n && FilunaI18n.t ? FilunaI18n.t(s) : s; }

	// Texto da chave no idioma da tela: { titulo, texto } ou null.
	function texto(chave) {
		var t = textos()[chave];
		if (!t || !t.titulo || !t.texto) return null;
		return { titulo: tr(t.titulo), texto: tr(t.texto) };
	}

	function chaveDe(el) {
		for (var e = el; e && e.nodeType == 1; e = e.parentNode)
			if (e.getAttribute && e.getAttribute("data-ajuda")) return e;
		return null;
	}

	function devolverTitulo() {
		if (alvo && tituloGuardado !== null) {
			if (!alvo.getAttribute("title")) alvo.setAttribute("title", tituloGuardado);
		}
		tituloGuardado = null;
	}

	function esconder() {
		if (relogio) { clearTimeout(relogio); relogio = null; }
		if (cartao && cartao.parentNode) cartao.parentNode.removeChild(cartao);
		if (alvo && alvo.removeAttribute && alvo.getAttribute("aria-describedby") == "fl-autoajuda") alvo.removeAttribute("aria-describedby");
		devolverTitulo();
		cartao = null;
		alvo = null;
	}

	function posicionar(el) {
		var r = el.getBoundingClientRect(), vw = window.innerWidth || 1024, vh = window.innerHeight || 768;
		var w = cartao.offsetWidth || 300, h = cartao.offsetHeight || 90, m = 8;
		var x = Math.max(m, Math.min(r.left, vw - w - m));
		var y = r.bottom + m;
		if (y + h > vh - m) y = Math.max(m, r.top - h - m);   // sem espaço embaixo: em cima
		cartao.style.left = Math.round(x) + "px";
		cartao.style.top = Math.round(y) + "px";
	}

	function mostrar(el) {
		var chave = el.getAttribute("data-ajuda"), t = texto(chave);
		if (!ligada || !t) { if (!t) devolverTitulo(); return false; }   // sem texto: volta a dica de sempre (title)
		esconder();
		alvo = el;
		// a dica curta do navegador sairia por cima do cartão: guarda e devolve ao sair
		var titulo = el.getAttribute("title");
		if (titulo) { tituloGuardado = titulo; el.removeAttribute("title"); }
		cartao = document.createElement("div");
		cartao.className = "fl-autoajuda sem-traducao";   // já vai traduzido; o tradutor das telas não mexe
		cartao.id = "fl-autoajuda";
		cartao.setAttribute("role", "tooltip");
		cartao.setAttribute("data-chave", chave);
		var b = document.createElement("b");
		b.textContent = t.titulo;
		var p = document.createElement("p");
		p.textContent = t.texto;
		cartao.appendChild(b);
		cartao.appendChild(p);
		(document.body || document.documentElement).appendChild(cartao);
		el.setAttribute("aria-describedby", "fl-autoajuda");
		posicionar(el);
		return true;
	}

	function agendar(el) {
		if (!ligada || !el || el === alvo) return;
		esconder();
		relogio = setTimeout(function () { relogio = null; mostrar(el); }, ESPERA);
		alvo = el;   // marca para o mouseout saber de quem é a espera
		// a dica curta do navegador (title) aparecia durante a espera e ficava junto com o cartão: sai já aqui
		var titulo = el.getAttribute("title");
		if (titulo) { tituloGuardado = titulo; el.removeAttribute("title"); }
	}

	document.addEventListener("mouseover", function (e) {
		var el = chaveDe(e.target);
		if (el) agendar(el);
		else if (alvo) esconder();
	}, true);
	document.addEventListener("mouseout", function (e) {
		if (!alvo) return;
		var para = e.relatedTarget;
		for (var x = para; x; x = x.parentNode) if (x === alvo) return;   // foi para dentro do mesmo elemento
		esconder();
	}, true);
	document.addEventListener("focusin", function (e) { var el = chaveDe(e.target); if (el && ligada) { esconder(); mostrar(el); } }, true);
	document.addEventListener("focusout", function () { esconder(); }, true);
	document.addEventListener("mousedown", function () { esconder(); }, true);
	document.addEventListener("keydown", function (e) { if (e.key == "Escape") esconder(); }, true);
	window.addEventListener("scroll", function () { esconder(); }, true);
	window.addEventListener("blur", function () { esconder(); });

	function aplicar(v) {
		ligada = v !== false;
		lida = true;
		if (!ligada) esconder();
	}
	// Preferência: igual ao rodapé (Filuna.prefs(); sem valor guardado = ligada, como no programa).
	function atualizar() {
		if (!window.Filuna || !Filuna.prefs) return Promise.resolve(ligada);
		return Filuna.prefs().then(function (v) { aplicar((v || {})["interface.autoajuda"]); return ligada; }, function () { return ligada; });
	}

	function carregar() {
		if (!window.FILUNA_AUTOAJUDA && document.head) {
			var s = document.createElement("script");
			s.src = base + "autoajuda-textos.js";
			document.head.appendChild(s);
		}
		if (document.head && !document.getElementById("fl-autoajuda-css")) {
			var l = document.createElement("link");
			l.id = "fl-autoajuda-css";
			l.rel = "stylesheet";
			l.href = base + "autoajuda.css";
			document.head.appendChild(l);
		}
		if (window.Filuna && Filuna.ouvir) {
			Filuna.ouvir("preferencias", function (d) { if (d && d.valores && "interface.autoajuda" in d.valores) aplicar(d.valores["interface.autoajuda"]); else atualizar(); });
			Filuna.ouvir("mostrar", function () { atualizar(); });
		}
		atualizar();
	}

	window.FilunaAutoajuda = {
		ligada: function () { return ligada; },
		lida: function () { return lida; },
		ligar: function (v) { aplicar(v); },   // o rodapé avisa na hora quando a chave muda
		atualizar: atualizar,
		texto: texto,
		mostrar: function (el) { return mostrar(el); },
		esconder: esconder,
		aberto: function () { return cartao; }
	};

	if (document.readyState == "loading") document.addEventListener("DOMContentLoaded", carregar);
	else carregar();
})();
