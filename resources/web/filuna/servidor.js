/* Terminal do servidor (servidor.html). Pedido do dono, 10/12/2026; visual aprovado no mesmo dia.
 * - Cada aba é uma sessão do ssh do Windows (Filuna.nativo "terminal.abrir"); o que chega ("terminal.saida", base64)
 *   vai para um xterm.js. O xterm é a verdade (cores, \r, programas de tela cheia); os cartões são desenhados a partir
 *   dele: o servidor marca o começo (OSC 133;C) e o fim (OSC 133;D;código) de cada comando.
 * - Até o primeiro prompt (senha da chave) e com programas de tela cheia (htop, nano, vim) o xterm aparece inteiro.
 * - Painel ao vivo e liberação da chave: site (/api/slicer/v1/servidor, só o dono). O terminal não depende do site. */
(function () {
	"use strict";
	var $ = function (id) { return document.getElementById(id); };
	var esc = function (s) { return String(s == null ? "" : s).replace(/[&<>"']/g, function (c) { return { "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]; }); };
	var MAX_ABAS = 3;
	var S = { abas: [], atual: -1, info: null, servidor: null, chaveFp: "", chaveEstado: "", classico: false, hist: [], histPos: -1, sugSel: 0, dono: true };

	var ICONE = {
		ok: '<svg class="i sv-ok" viewBox="0 0 24 24" style="stroke-width:2.5"><path d="M5 12.5l4.5 4.5L19 7"/></svg>',
		err: '<svg class="i sv-er" viewBox="0 0 24 24" style="stroke-width:2.5"><path d="M6 6l12 12M18 6L6 18"/></svg>',
		copiar: '<svg class="i" viewBox="0 0 24 24"><rect x="8" y="8" width="12" height="12" rx="2"/><path d="M16 8V6a2 2 0 0 0-2-2H6a2 2 0 0 0-2 2v8a2 2 0 0 0 2 2h2"/></svg>',
		filuna: '<svg class="i" viewBox="0 0 24 24"><path d="M12 3l2.2 5.8L20 11l-5.8 2.2L12 19l-2.2-5.8L4 11l5.8-2.2z"/></svg>',
		chave: '<svg class="i" viewBox="0 0 24 24"><rect x="5" y="11" width="14" height="10" rx="2"/><path d="M8 11V8a4 4 0 0 1 8 0v3"/></svg>'
	};

	// Comandos conhecidos (sugestões com explicação). perigo = pede confirmação antes de rodar.
	var CATALOGO = [
		["systemctl status filuna-v2 --no-pager", "Estado do site"],
		["journalctl -u filuna-v2 -p err --since -1h --no-pager", "Erros do site na última hora"],
		["journalctl -u filuna-v2 -f -n 30", "Log do site ao vivo"],
		["tail -15 /srv/filuna-v2/publicacoes.log", "Últimas publicações do site"],
		["df -h / ; free -h ; uptime", "Disco, memória e carga"],
		["htop", "Processos (tela cheia)"],
		["systemctl restart filuna-v2", "Reinicia o site", 1],
		["systemctl restart filuna-claude-wa", "Reinicia a Filuna do WhatsApp", 1],
		["systemctl status filuna-ssh-chaves --no-pager", "Chaves SSH liberadas"],
		["fail2ban-client status", "Bloqueios de invasão"],
		["ufw status", "Firewall"],
		["filuna-solucao procurar ", "Procurar nas soluções registradas"],
		["ss -ltnp", "Portas abertas"],
		["tail -50 /var/log/nginx/error.log", "Erros do nginx"]
	];
	// O comando pode vir depois de sudo, noutra linha, dentro de $( ) ou com o caminho inteiro.
	var PERIGO = /(^|[;&|\n(`{]\s*)(sudo\s+(-\S+\s+)*)?((\/usr)?\/s?bin\/)?(systemctl\s+(restart|stop|disable|kill)|reboot|shutdown|poweroff|halt|rm\s|dd\s|mkfs|chmod\s+-R|chown\s+-R|kill(all)?\s|ufw\s+(deny|delete|disable|reset)|apt(-get)?\s+(remove|purge)|bash\s+\/srv\/filuna-v2\/publicar)/;
	var ACOES = [
		{ t: "Estado do site", k: "F1", c: CATALOGO[0][0], ic: '<path d="M3 12h4l3-7 4 14 3-7h4"/>' },
		{ t: "Erros da última hora", k: "F2", c: CATALOGO[1][0], ic: '<circle cx="12" cy="12" r="9"/><path d="M12 7v6M12 16.5v.5"/>' },
		{ t: "Log ao vivo", k: "F3", c: CATALOGO[2][0], ic: '<path d="M4 6h16M4 12h16M4 18h10"/>' },
		{ t: "Publicações", k: "F4", c: CATALOGO[3][0], ic: '<path d="M12 20V10M6 20v-6M18 20V4"/>' },
		{ t: "Disco e memória", k: "F5", c: CATALOGO[4][0], ic: '<rect x="3" y="4" width="18" height="6" rx="2"/><rect x="3" y="14" width="18" height="6" rx="2"/>' },
		{ t: "Reiniciar o site…", k: "", c: CATALOGO[6][0], ic: '<path d="M20 12a8 8 0 1 1-2.3-5.6M20 4v5h-5"/>', perigo: 1 }
	];

	// ------------------------------------------------------------------ utilidades
	function b64bytes(b64) { var s = atob(b64), u = new Uint8Array(s.length); for (var i = 0; i < s.length; i++) u[i] = s.charCodeAt(i); return u; }
	function hora(d) { return (d || new Date()).toLocaleTimeString("pt-BR", { hour: "2-digit", minute: "2-digit" }); }
	function dur(ms) { return ms < 1000 ? (ms / 1000).toFixed(1).replace(".", ",") + " s" : ms < 60000 ? (ms / 1000).toFixed(1).replace(".", ",") + " s" : Math.floor(ms / 60000) + " min " + Math.round(ms % 60000 / 1000) + " s"; }
	function copiar(t) {
		var a = document.createElement("textarea"); a.value = t; a.style.position = "fixed"; a.style.opacity = "0"; document.body.appendChild(a); a.select();
		try { document.execCommand("copy"); } catch (e) {} document.body.removeChild(a);
	}
	function aba() { return S.abas[S.atual] || null; }
	// Impressão digital da chave (igual ao ssh-keygen -l): para achar a chave deste PC na lista do site.
	function impressao(pub) {
		try {
			var b = b64bytes((pub || "").split(/\s+/)[1] || "");
			return crypto.subtle.digest("SHA-256", b).then(function (h) {
				var s = "", a = new Uint8Array(h); for (var i = 0; i < a.length; i++) s += String.fromCharCode(a[i]);
				return "SHA256:" + btoa(s).replace(/=+$/, "");
			});
		} catch (e) { return Promise.resolve(""); }
	}

	// ------------------------------------------------------------------ abas e sessões
	function novaAba() {
		if (S.abas.length >= MAX_ABAS || !S.info || !S.info.tem_chave) return;
		var a = { n: (S.abas.reduce(function (m, x) { return Math.max(m, x.n); }, 0) + 1), id: 0, estado: "conectando", integrada: false,
			blocos: [], rodando: null, cwd: "~", el: document.createElement("div"), xtEl: document.createElement("div") };
		a.xtEl.className = "sv-xt"; $("sv-area").appendChild(a.xtEl);
		a.term = new Terminal({ cursorBlink: true, fontSize: 13, fontFamily: "SvMono, Consolas, monospace", scrollback: 10000, allowProposedApi: true,
			theme: { background: "#110d17", foreground: "#efe9f5", cursor: "#FF2E8A", selectionBackground: "#7B4BFF66",
				black: "#2a2333", red: "#ff5c6c", green: "#3ddc97", yellow: "#ffc46b", blue: "#8f74ff", magenta: "#FF2E8A", cyan: "#5fd4e8", white: "#efe9f5",
				brightBlack: "#6f667c", brightRed: "#ff8a95", brightGreen: "#7ff0bf", brightYellow: "#ffd897", brightBlue: "#b3a1ff", brightMagenta: "#ff6fb0", brightCyan: "#9ae6f2", brightWhite: "#ffffff" } });
		a.fit = new FitAddon.FitAddon(); a.ser = new SerializeAddon.SerializeAddon();
		a.term.loadAddon(a.fit); a.term.loadAddon(a.ser); a.term.open(a.xtEl);
		a.term.onData(function (d) { if (a.id) Filuna.nativo("terminal.escrever", { id: a.id, texto: d }).catch(function () {}); });
		a.term.buffer.onBufferChange(function () { mostrarModo(); });
		// marcas do servidor (terminal-bashrc)
		a.term.parser.registerOscHandler(133, function (dado) {
			var p = dado.split(";");
			if (p[0] == "A") { if (!a.integrada) { a.integrada = true; a.estado = "pronto"; pintarAbas(); mostrarModo(); focarEntrada(); } }
			else if (p[0] == "C") comecou(a);
			else if (p[0] == "D") terminou(a, parseInt(p[1] || "0", 10));
			return true;
		});
		a.term.parser.registerOscHandler(7, function (dado) { var m = /^file:\/\/[^\/]*(\/.*)$/.exec(dado); if (m) { var pasta = m[1]; try { pasta = decodeURIComponent(pasta); } catch (e) {} a.cwd = pasta.replace(/^\/root(?=\/|$)/, "~"); chip(); } return true; });
		S.abas.push(a); S.atual = S.abas.length - 1;
		requestAnimationFrame(function () {
			try { a.fit.fit(); } catch (e) {}
			Filuna.nativo("terminal.abrir", { modo: "ssh", colunas: a.term.cols, linhas: a.term.rows }).then(function (r) {
				if (a.fechada) return Filuna.nativo("terminal.fechar", { id: r.id }).catch(function () {});   // a aba já foi fechada
				a.id = r.id; a.estado = "login"; pintarAbas(); mostrarModo();
				a.term.writeln("\x1b[38;5;141mConectando ao filuna3d.com… Digite a senha da chave deste PC quando ela for pedida.\x1b[0m");
				a.term.focus();
			}, function (e) { if (a.fechada) return; a.estado = "caiu"; a.erro = e.message; pintarAbas(); mostrarModo(); pintarBlocos(); });
		});
		pintarAbas(); pintarBlocos(); mostrarModo();
	}
	function fecharAba(i) {
		var a = S.abas[i]; if (!a) return;
		clearInterval(a.vivo); a.rodando = null; a.fechada = true;
		if (a.id) Filuna.nativo("terminal.fechar", { id: a.id }).catch(function () {});
		try { a.term.dispose(); } catch (e) {}
		a.xtEl.remove(); S.abas.splice(i, 1); S.atual = Math.min(S.atual, S.abas.length - 1);
		pintarAbas(); pintarBlocos(); mostrarModo();
	}
	function reconectar(a) {
		clearInterval(a.vivo);
		a.integrada = false; a.estado = "conectando"; a.rodando = null; pintarAbas(); mostrarModo();
		Filuna.nativo("terminal.abrir", { modo: "ssh", colunas: a.term.cols, linhas: a.term.rows }).then(function (r) {
			if (a.fechada) return Filuna.nativo("terminal.fechar", { id: r.id }).catch(function () {});
			a.id = r.id; a.estado = "login"; pintarAbas(); mostrarModo(); a.term.focus();
		}, function (e) { if (a.fechada) return; a.estado = "caiu"; a.erro = e.message; pintarAbas(); pintarBlocos(); mostrarModo(); });
	}
	Filuna.ouvir("terminal.saida", function (d) {
		var a = S.abas.filter(function (x) { return x.id == d.id; })[0];
		if (a) a.term.write(b64bytes(d.b64));
		else if (S.chaveSessao && S.chaveSessao.id == d.id) S.chaveSessao.term.write(b64bytes(d.b64));
	});
	Filuna.ouvir("terminal.fim", function (d) {
		if (S.chaveSessao && S.chaveSessao.id == d.id) return chaveCriada(d.codigo);
		var a = S.abas.filter(function (x) { return x.id == d.id; })[0];
		if (!a) return;
		a.id = 0; a.estado = "caiu"; a.integrada = false;
		if (a.rodando) terminou(a, 255, true);
		a.erro = d.codigo == 255 ? "Não deu para entrar no servidor (senha errada, chave ainda não liberada ou servidor fora do ar)." : "A sessão terminou.";
		pintarAbas(); pintarBlocos(); mostrarModo(); estadoGeral();
	});

	// ------------------------------------------------------------------ blocos
	function linhaCursor(a) { var b = a.term.buffer.active; return b.baseY + b.cursorY; }
	function comecou(a) {
		var b = a.rodando;
		if (!b) { // comando digitado no modo clássico: o texto está na linha do prompt
			var linha = a.term.buffer.active.getLine(linhaCursor(a) - 1), txt = linha ? linha.translateToString(true) : "";
			var i = txt.indexOf("# "); b = { cmd: (i >= 0 ? txt.slice(i + 2) : txt).trim() || "(comando)", inicio: Date.now() };
			a.blocos.push(b); a.rodando = b;
		}
		b.marca = a.term.registerMarker(0); b.html = ""; b.inicio = Date.now();
		pintarBlocos();
		clearInterval(a.vivo);
		a.vivo = setInterval(function () { if (a.rodando === b) { atualizarSaida(a, b, false); pintarBloco(a, b); } }, 200);
	}
	function terminou(a, codigo, caiu) {
		var b = a.rodando; if (!b) return;
		clearInterval(a.vivo); a.rodando = null;
		b.codigo = codigo; b.dur = Date.now() - b.inicio; b.caiu = !!caiu;
		atualizarSaida(a, b, true);
		pintarBloco(a, b); chip();
		if (b === a.blocos[a.blocos.length - 1]) rolar();
	}
	// HTML da saída a partir do xterm (cores e \r já resolvidos), da marca do começo até o cursor.
	function atualizarSaida(a, b, fim) {
		if (!b.marca || b.marca.isDisposed || b.marca.line < 0) return;
		var ini = b.marca.line, ate = linhaCursor(a), x = a.term.buffer.active.cursorX;
		if (x == 0 || fim && ate > ini && x == 0) ate -= 1;
		if (ate < ini) { b.html = ""; return; }
		a.term.selectLines(ini, ate);
		var h = a.ser.serializeAsHTML({ onlySelection: true, includeGlobalBackground: true });
		a.term.clearSelection();
		var m = /<pre>([\s\S]*)<\/pre>/.exec(h); b.html = m ? m[1] : "";
		b.texto = [];
		for (var i = ini; i <= ate; i++) { var l = a.term.buffer.active.getLine(i); if (l) b.texto.push(l.translateToString(true)); }
		b.texto = b.texto.join("\n").replace(/\s+$/, "");
		if (/^\s*$/.test(b.texto)) b.html = "";
	}
	function htmlBloco(a, b, i) {
		var rod = a.rodando === b, falhou = !rod && b.codigo != null && b.codigo != 0;
		var st = rod ? '<span class="sv-gira"></span>' : b.codigo == null ? '<span class="sv-gira" style="animation:none;opacity:.4"></span>' : falhou ? ICONE.err : ICONE.ok;
		var meta = rod ? "rodando · Ctrl C para parar" : b.codigo == null ? "esperando" :
			(falhou ? '<span class="sv-er">' + (b.caiu ? "conexão caiu" : "código " + b.codigo) + "</span> · " : "") + dur(b.dur || 0) + " · " + hora(new Date(b.inicio));
		var acoes = rod ? "" : '<button data-ajuda="servidor.copiar_bloco" data-copiar="' + i + '" title="Copiar comando e saída">' + ICONE.copiar + '</button><button data-ajuda="servidor.perguntar_filuna" data-filuna="' + i + '" title="Perguntar à Filuna">' + ICONE.filuna + "</button>";
		var resp = (b.respostas || []).map(function (r) { return '<div class="sv-resp"><b>Filuna:</b> ' + esc(r) + "</div>"; }).join("") +
			(b.perguntando ? '<div class="sv-resp"><b>Filuna:</b> pensando…</div>' : "");
		return '<div class="sv-b' + (falhou ? " falhou" : "") + (rod ? " rodando" : "") + '" data-i="' + i + '"><div class="cab">' + st +
			'<span class="cmd"><span class="pr">' + esc(b.cwd || a.cwd) + "</span>" + esc(b.cmd) + '</span><span class="meta">' + meta + acoes + "</span></div>" +
			'<div class="saida">' + (b.html ? "<pre>" + b.html + "</pre>" : "") + "</div>" +
			(falhou && !b.respostas && !b.perguntando ? '<button data-ajuda="servidor.perguntar_filuna" class="sv-fil" data-filuna="' + i + '">' + ICONE.filuna + "Perguntar à Filuna</button>" : "") + resp + "</div>";
	}
	function pintarBloco(a, b) {
		if (aba() !== a) return;
		var i = a.blocos.indexOf(b), el = $("sv-blocos").querySelector('.sv-b[data-i="' + i + '"]');
		if (!el) return pintarBlocos();
		var perto = estaNoFim();
		el.outerHTML = htmlBloco(a, b, i);
		if (perto) rolar();
	}
	function estaNoFim() { var c = $("sv-blocos"); return c.scrollHeight - c.scrollTop - c.clientHeight < 80; }
	function rolar() { var c = $("sv-blocos"); c.scrollTop = c.scrollHeight; }
	function pintarBlocos() {
		var a = aba(), c = $("sv-blocos");
		if (!S.dono) { c.innerHTML = '<div class="sv-vazio"><h1>Terminal do servidor</h1><p>Esta tela é só da conta do dono do Filuna.</p></div>'; return; }
		if (!a) {
			var info = S.info || {};
			c.innerHTML = '<div class="sv-vazio"><h1>Terminal do servidor</h1><p>Entra direto no servidor do Filuna pela porta 22, sem depender do site. ' +
				"Cada comando vira um cartão, com o resultado, o tempo e um botão para perguntar à Filuna.</p>" +
				(info.erro ? '<div class="sv-aviso">' + esc(info.erro) + "</div>" :
					info.tem_chave ? '<button data-ajuda="servidor.conectar" class="sv-bt mag" id="sv-conectar">' + ICONE.chave + "Conectar ao servidor</button>" :
					'<p>Primeiro crie a chave deste PC (no painel ao lado).</p>') + "</div>";
			var b = $("sv-conectar"); if (b) b.onclick = novaAba;
			return;
		}
		if (a.estado == "caiu" && !a.blocos.length) {
			c.innerHTML = '<div class="sv-vazio"><h1>Não conectou</h1><p>' + esc(a.erro || "") + '</p><button data-ajuda="servidor.reconectar" class="sv-bt mag" id="sv-recon">Tentar de novo</button></div>';
			$("sv-recon").onclick = function () { reconectar(a); };
			return;
		}
		c.innerHTML = a.blocos.map(function (b, i) { return htmlBloco(a, b, i); }).join("") +
			(a.estado == "caiu" ? '<div class="sv-aviso">' + esc(a.erro || "A sessão terminou.") + ' <button data-ajuda="servidor.reconectar" class="sv-bt sec" id="sv-recon" style="margin-left:8px">Reconectar</button></div>' : "");
		var r = $("sv-recon"); if (r) r.onclick = function () { reconectar(a); };
		rolar();
	}
	$("sv-blocos").addEventListener("click", function (e) {
		var a = aba(); if (!a) return;
		var c = e.target.closest("[data-copiar]"), f = e.target.closest("[data-filuna]");
		if (c) { var b = a.blocos[+c.dataset.copiar]; copiar("$ " + b.cmd + "\n" + (b.texto || "")); }
		if (f) perguntar(a, a.blocos[+f.dataset.filuna]);
	});

	// Perguntar à Filuna: vai ao Claude do servidor (mesma conversa da aba Claude do app Filuna Admin).
	function perguntar(a, b) {
		if (b.perguntando) return;
		b.perguntando = true; pintarBloco(a, b);
		var texto = "No terminal do servidor (Filuna Slicer) rodei:\n$ " + b.cmd + "\n(código " + (b.codigo == null ? "?" : b.codigo) + ")\nSaída:\n" +
			(b.texto || "(sem saída)").slice(-6000) + "\n\nO que aconteceu e como resolver? Consulte e registre na pasta de soluções.";
		Filuna.api("POST", "/servidor/filuna", { texto: texto }).then(function (r) {
			var depois = r.id, fim = Date.now() + 5 * 60000;
			(function ler() {
				Filuna.api("GET", "/servidor/filuna?depois=" + depois).then(function (d) {
					var novas = (d.mensagens || []).filter(function (m) { return m.autor != "eu"; });
					(d.mensagens || []).forEach(function (m) { depois = Math.max(depois, m.id); });
					if (novas.length) { b.respostas = (b.respostas || []).concat(novas.map(function (m) { return m.texto; })); b.perguntando = false; pintarBloco(a, b); }
					if (b.perguntando && Date.now() < fim) setTimeout(ler, 3000);
					else if (b.perguntando) { b.perguntando = false; b.respostas = ["Ainda sem resposta aqui. A conversa continua na aba Claude do app Filuna Admin."]; pintarBloco(a, b); }
				}, function () { if (Date.now() < fim) setTimeout(ler, 5000); else { b.perguntando = false; b.respostas = ["Sem conexão com a Filuna agora. Tente de novo."]; pintarBloco(a, b); } });
			})();
		}, function (e) { b.perguntando = false; b.respostas = [(e && e.erro) || "Não deu para falar com a Filuna agora."]; pintarBloco(a, b); });
	}

	// ------------------------------------------------------------------ entrada de comandos
	function chip() {
		var a = aba(), c = $("sv-chip");
		if (a && a.rodando) { c.textContent = "enviar para o comando"; c.className = "sv-chip roda"; }
		else { c.textContent = "root@filuna " + (a ? a.cwd : "~"); c.className = "sv-chip"; }
	}
	function focarEntrada() { if (!S.classico) $("sv-cmd").focus(); }
	function enviar(cmd, confirmado) {
		var a = aba(); if (!a || !a.id) return;
		if (a.rodando) { Filuna.nativo("terminal.escrever", { id: a.id, texto: cmd + "\r" }).catch(function () {}); return; }
		var t = cmd.trim(); if (!t) return;
		if (t == "clear" || t == "cls") { a.blocos = []; pintarBlocos(); return; }
		if (!confirmado && PERIGO.test(t)) return confirmar(t);
		S.hist = [t].concat(S.hist.filter(function (h) { return h != t; })).slice(0, 200); S.histPos = -1;
		Filuna.guardarLocal("servidor.historico", S.hist);
		var b = { cmd: t, inicio: Date.now(), cwd: a.cwd }; a.blocos.push(b); a.rodando = b; pintarBlocos(); chip();
		Filuna.nativo("terminal.escrever", { id: a.id, texto: t + "\r" }).catch(function () {});
	}
	function confirmar(cmd) {
		var f = document.createElement("div"); f.className = "sv-fundo";
		f.innerHTML = '<div class="sv-jan" role="dialog" aria-modal="true"><h2>Rodar este comando?</h2><p>Ele muda algo no servidor. Se for reiniciar o site, ele fica alguns segundos fora do ar.</p>' +
			"<pre>" + esc(cmd) + '</pre><div class="bts"><button data-ajuda="servidor.nao_rodar" class="sv-bt sec" id="sv-nao">Cancelar</button><button data-ajuda="servidor.rodar_comando" class="sv-bt mag" id="sv-sim">Rodar</button></div></div>';
		document.body.appendChild(f);
		$("sv-sim").focus();
		$("sv-nao").onclick = function () { f.remove(); focarEntrada(); };
		$("sv-sim").onclick = function () { f.remove(); enviar(cmd, true); focarEntrada(); };
		f.addEventListener("keydown", function (e) { if (e.key == "Escape") { f.remove(); focarEntrada(); } });
	}
	function sugestoes() {
		var q = $("sv-cmd").value.trim().toLowerCase(), a = aba();
		if (a && a.rodando) return [];
		var lista = S.hist.map(function (h) { return [h, "do histórico"]; }).concat(CATALOGO), vistos = {};
		return lista.filter(function (s) {
			if (vistos[s[0]]) return false; vistos[s[0]] = 1;
			return S.paleta && !q ? true : q.length >= 2 && (s[0].toLowerCase().indexOf(q) >= 0 || s[1].toLowerCase().indexOf(q) >= 0) && s[0].trim() != q;
		}).slice(0, S.paleta ? 9 : 5);
	}
	function pintarSug() {
		var l = sugestoes(), el = $("sv-sug");
		S.sugLista = l; S.sugSel = Math.min(S.sugSel, Math.max(0, l.length - 1));
		el.innerHTML = l.map(function (s, i) {
			return '<div data-ajuda="servidor.sugestao" class="sv-s' + (i == S.sugSel ? " on" : "") + '" data-s="' + i + '"><code>' + esc(s[0]) + "</code>" +
				(s[2] || PERIGO.test(s[0]) ? '<span class="tag">pede confirmação</span>' : "") + '<span class="d">' + esc(s[1]) + "</span></div>";
		}).join("");
	}
	$("sv-sug").addEventListener("mousedown", function (e) {
		var s = e.target.closest("[data-s]"); if (!s) return; e.preventDefault();
		$("sv-cmd").value = S.sugLista[+s.dataset.s][0]; S.paleta = false; pintarSug(); $("sv-cmd").focus();
	});
	$("sv-cmd").addEventListener("input", function () { S.sugSel = 0; this.style.height = "20px"; this.style.height = Math.min(120, this.scrollHeight) + "px"; pintarSug(); });
	$("sv-cmd").addEventListener("blur", function () { setTimeout(function () { S.paleta = false; $("sv-sug").innerHTML = ""; }, 150); });
	$("sv-cmd").addEventListener("keydown", function (e) {
		var a = aba(), l = S.sugLista || [];
		if (e.ctrlKey && (e.key == "c" || e.key == "C") && this.selectionStart == this.selectionEnd) { if (a && a.id) Filuna.nativo("terminal.escrever", { id: a.id, texto: "\x03" }); e.preventDefault(); return; }
		if (e.ctrlKey && (e.key == "d" || e.key == "D") && a && a.rodando) { Filuna.nativo("terminal.escrever", { id: a.id, texto: "\x04" }); e.preventDefault(); return; }
		if (l.length && (e.key == "ArrowDown" || e.key == "ArrowUp")) { S.sugSel = (S.sugSel + (e.key == "ArrowDown" ? 1 : l.length - 1)) % l.length; pintarSug(); e.preventDefault(); return; }
		if (e.key == "Tab") { if (l.length) { this.value = l[S.sugSel][0]; S.paleta = false; pintarSug(); } e.preventDefault(); return; }
		if (e.key == "Escape") { S.paleta = false; $("sv-sug").innerHTML = ""; return; }
		if (e.key == "Enter" && !e.shiftKey) {
			e.preventDefault();
			var v = S.paleta && l.length ? l[S.sugSel][0] : this.value;
			S.paleta = false; this.value = ""; this.style.height = "20px"; $("sv-sug").innerHTML = ""; enviar(v); return;
		}
		if (!l.length && (e.key == "ArrowUp" || e.key == "ArrowDown") && S.hist.length && this.value.indexOf("\n") < 0) {
			S.histPos = Math.max(-1, Math.min(S.hist.length - 1, S.histPos + (e.key == "ArrowUp" ? 1 : -1)));
			this.value = S.histPos < 0 ? "" : S.hist[S.histPos]; e.preventDefault();
		}
	});
	document.addEventListener("keydown", function (e) {
		if (e.ctrlKey && (e.key == "k" || e.key == "K")) { e.preventDefault(); abrirPaleta(); }
		var n = /^F([1-5])$/.exec(e.key); if (n && ACOES[+n[1] - 1]) { e.preventDefault(); acao(ACOES[+n[1] - 1]); }
	});
	function abrirPaleta() { if (S.classico) alternarModo(); S.paleta = true; S.sugSel = 0; $("sv-cmd").focus(); pintarSug(); }
	$("sv-busca").onclick = abrirPaleta;

	// ------------------------------------------------------------------ modo (cartões ou terminal inteiro)
	function mostrarModo() {
		var a = aba();
		S.abas.forEach(function (x) { x.xtEl.classList.add("escondido"); });
		var inteiro = a && (S.classico || !a.integrada && a.estado != "caiu" || a.term.buffer.active.type == "alternate");
		if (a && inteiro) { a.xtEl.classList.remove("escondido"); setTimeout(function () { try { a.fit.fit(); } catch (e) {} a.term.focus(); }, 0); }
		$("sv-blocos").style.visibility = inteiro ? "hidden" : "visible";
		$("sv-entrada").style.display = inteiro ? "none" : "";
		$("sv-modo").textContent = S.classico ? "Cartões" : "Terminal clássico";
		estadoGeral(); chip();
	}
	function alternarModo() { S.classico = !S.classico; mostrarModo(); if (!S.classico) { pintarBlocos(); focarEntrada(); } }
	$("sv-modo").onclick = alternarModo;
	function pintarAbas() {
		$("sv-lista-abas").innerHTML = S.abas.map(function (a, i) {
			var cor = a.estado == "pronto" ? "ok" : a.estado == "caiu" ? "err" : "esp";
			return '<div data-ajuda="servidor.aba" class="sv-aba' + (i == S.atual ? " on" : "") + '" data-a="' + i + '"><span class="sv-pt ' + cor + '"></span>Servidor ' + a.n +
				'<button data-ajuda="servidor.fechar_aba" class="x" data-x="' + i + '" title="Fechar">×</button></div>';
		}).join("");
		$("sv-nova").style.display = S.abas.length && S.abas.length < MAX_ABAS ? "" : "none";
		estadoGeral();
	}
	$("sv-lista-abas").addEventListener("click", function (e) {
		var x = e.target.closest("[data-x]"); if (x) return fecharAba(+x.dataset.x);
		var t = e.target.closest("[data-a]"); if (t) { S.atual = +t.dataset.a; pintarAbas(); pintarBlocos(); mostrarModo(); }
	});
	$("sv-nova").onclick = novaAba;
	function estadoGeral() {
		var a = aba(), pt = $("sv-pt"), t = $("sv-estado");
		var e = !a ? ["", "Desconectado"] : a.estado == "pronto" ? ["ok", "Conectado"] : a.estado == "caiu" ? ["err", "Desconectado"] : a.estado == "login" ? ["esp", "Esperando a senha da chave"] : ["esp", "Conectando…"];
		pt.className = "sv-pt " + e[0]; t.textContent = e[1];
		var pode = a && a.estado == "pronto";
		document.querySelectorAll(".sv-ac").forEach(function (b) { b.disabled = !pode; });
	}
	window.addEventListener("resize", function () {
		S.abas.forEach(function (a) {
			try { a.fit.fit(); } catch (e) {}
			if (a.id) Filuna.nativo("terminal.tamanho", { id: a.id, colunas: a.term.cols, linhas: a.term.rows }).catch(function () {});
		});
	});

	// ------------------------------------------------------------------ painel ao vivo e ações
	function acao(x) { if (!aba() || aba().estado != "pronto") return; if (S.classico) alternarModo(); if (x.perigo) confirmar(x.c); else enviar(x.c); }
	$("sv-acoes").innerHTML = ACOES.map(function (x, i) {
		return '<button data-ajuda="servidor.acao_rapida" class="sv-ac' + (x.perigo ? " perigo" : "") + '" data-ac="' + i + '" disabled><svg class="i" viewBox="0 0 24 24">' + x.ic + "</svg>" + esc(x.t) +
			(x.k ? '<span class="k">' + x.k + "</span>" : "") + "</button>";
	}).join("");
	$("sv-acoes").addEventListener("click", function (e) { var b = e.target.closest("[data-ac]"); if (b) acao(ACOES[+b.dataset.ac]); });
	function medidor(id, pct, texto) {
		$(id).textContent = texto; $(id).className = "v"; $(id + "-b").style.width = Math.max(0, Math.min(100, pct)) + "%";
	}
	function lerServidor() {
		return Filuna.api("GET", "/servidor").then(function (d) {
			S.servidor = d; S.dono = true;
			var e = d.estado || {};
			if (d._offline) { $("sv-site").textContent = "Sem resposta"; $("sv-site").className = "v err"; $("sv-site-b").style.width = "0"; }
			else { $("sv-site").textContent = "No ar"; $("sv-site").className = "v ok"; $("sv-site-b").style.width = "100%"; $("sv-site-b").style.background = "var(--sv-ok)"; }
			var disco = e.disco && e.disco.usado_pct, mem = e.memoria && e.memoria.usado_pct, carga = e.carga && e.carga[0];
			if (disco != null) medidor("sv-disco", disco, Math.round(disco) + "%");
			if (mem != null) medidor("sv-mem", mem, Math.round(mem) + "%");
			if (carga != null) medidor("sv-carga", carga * 25, String(carga.toFixed(2)).replace(".", ","));
			pintarChave();
		}, function (err) {
			if (err && err.status == 404) { S.dono = false; pintarBlocos(); $("sv-app").querySelector(".sv-lado").style.visibility = "hidden"; $("sv-entrada").style.display = "none"; return; }
			$("sv-site").textContent = "Sem resposta"; $("sv-site").className = "v err"; $("sv-site-b").style.width = "0";
			pintarChave();
		});
	}

	// ------------------------------------------------------------------ chave deste PC
	function pintarChave() {
		var c = $("sv-chave"), info = S.info || {};
		if (info.erro) { c.innerHTML = '<div class="l">' + ICONE.chave + '<b style="color:#ffd2b5">Falta preparar o Windows</b></div><div>' + esc(info.erro) + "</div>"; return; }
		if (!info.tem_chave) {
			c.innerHTML = '<div class="l">' + ICONE.chave + "Este PC ainda não tem chave</div><div>A chave fica só neste computador, protegida por uma senha que você cria agora.</div>" +
				'<button data-ajuda="servidor.criar_chave" class="sv-bt mag" id="sv-criar">Criar a chave deste PC</button>';
			$("sv-criar").onclick = criarChave; return;
		}
		var lista = (S.servidor && S.servidor.chaves) || [], minha = lista.filter(function (k) { return k.impressao == S.chaveFp; })[0];
		var estado = minha ? minha.estado : S.servidor ? "nao" : "?";
		var txt = { instalada: "Chave deste PC liberada no servidor", pendente: "Esperando o servidor liberar a chave", erro: "O servidor recusou a chave", nao: "Chave criada, ainda não liberada", "?": "Chave deste PC protegida pela sua senha" }[estado];
		c.innerHTML = '<div class="l">' + ICONE.chave + esc(txt) + "</div><code>" + esc(S.chaveFp) + "</code>" +
			(estado == "nao" ? '<button data-ajuda="servidor.pedir_liberacao" class="sv-bt sec" id="sv-liberar">Pedir a liberação</button>' : "") + (minha && minha.erro ? "<div>Motivo: " + esc(minha.erro) + "</div>" : "");
		var b = $("sv-liberar"); if (b) b.onclick = pedirLiberacao;
		clearTimeout(S.relogioChave);
		if (estado == "pendente") S.relogioChave = setTimeout(lerServidor, 4000);
	}
	function pedirLiberacao() {
		return Filuna.nativo("terminal.preparar").then(function (i) {
			S.info = i;
			return Filuna.api("POST", "/servidor/chave", { publica: i.chave_publica, aparelho: i.aparelho || "PC" });
		}).then(lerServidor, function (e) { $("sv-chave").insertAdjacentHTML("beforeend", '<div class="sv-aviso">' + esc((e && e.erro) || e.message || "Não deu.") + "</div>"); });
	}
	// A chave é criada pelo ssh-keygen do Windows num terminal pequeno: ele pergunta a senha duas vezes e é você quem digita.
	function criarChave() {
		var f = document.createElement("div"); f.className = "sv-fundo";
		f.innerHTML = '<div class="sv-jan" role="dialog" aria-modal="true"><h2>Criar a chave deste PC</h2><p>O Windows vai pedir uma senha para a chave, duas vezes. Crie uma senha forte e guarde: ela é pedida a cada conexão. O Filuna não vê essa senha.</p>' +
			'<div class="xt" id="sv-xt-chave"></div><div class="bts"><button data-ajuda="servidor.fechar_chave" class="sv-bt sec" id="sv-ch-fechar">Fechar</button></div></div>';
		document.body.appendChild(f);
		var term = new Terminal({ fontSize: 13, fontFamily: "SvMono, Consolas, monospace", theme: { background: "#110d17", foreground: "#efe9f5", cursor: "#FF2E8A" } });
		var fit = new FitAddon.FitAddon(); term.loadAddon(fit); term.open($("sv-xt-chave")); fit.fit(); term.focus();
		var sessao = S.chaveSessao = { id: 0, term: term, fundo: f };
		term.onData(function (d) { if (S.chaveSessao && S.chaveSessao.id) Filuna.nativo("terminal.escrever", { id: S.chaveSessao.id, texto: d }); });
		$("sv-ch-fechar").onclick = function () { if (S.chaveSessao && S.chaveSessao.id) Filuna.nativo("terminal.fechar", { id: S.chaveSessao.id }); f.remove(); S.chaveSessao = null; };
		Filuna.nativo("terminal.abrir", { modo: "chave", colunas: term.cols, linhas: term.rows }).then(function (r) { if (S.chaveSessao !== sessao) return Filuna.nativo("terminal.fechar", { id: r.id }).catch(function () {}); sessao.id = r.id; },
			function (e) { term.writeln("\x1b[31m" + e.message + "\x1b[0m"); });
	}
	function chaveCriada(codigo) {
		var s = S.chaveSessao; if (!s) return;
		s.term.writeln(codigo == 0 ? "\r\n\x1b[32mChave criada. Pedindo a liberação no servidor…\x1b[0m" : "\r\n\x1b[33mA chave não foi criada (código " + codigo + ").\x1b[0m");
		s.id = 0;
		Filuna.nativo("terminal.preparar").then(function (i) {
			S.info = i;
			if (!i.tem_chave) return;
			return impressao(i.chave_publica).then(function (fp) { S.chaveFp = fp; return pedirLiberacao(); }).then(function () {
				s.term.writeln("\x1b[32mPronto. Em poucos segundos o servidor libera a chave.\x1b[0m");
				setTimeout(function () { s.fundo.remove(); S.chaveSessao = null; pintarBlocos(); }, 1800);
			});
		});
	}

	// ------------------------------------------------------------------ início
	Filuna.iniciar().then(function () {
		Filuna.lerLocal("servidor.historico").then(function (h) { if (Array.isArray(h)) S.hist = h; }).catch(function () {});
		return Filuna.nativo("terminal.preparar");
	}).then(function (i) {
		S.info = i;
		return i.tem_chave ? impressao(i.chave_publica).then(function (fp) { S.chaveFp = fp; }) : null;
	}, function (e) { S.info = { erro: e.message || "O terminal não está disponível nesta versão." }; })
		.then(function () { pintarChave(); pintarBlocos(); pintarAbas(); estadoGeral(); lerServidor(); setInterval(lerServidor, 15000); });
})();
