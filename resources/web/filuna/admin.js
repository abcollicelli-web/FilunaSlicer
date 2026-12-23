/* Filuna Slicer Admin (item 6 da 2.5.107): a tela do modo administrador.
 * Entrada: a conta do Slicer precisa ser da equipe e a entrada é confirmada no app Filuna Admin (notificação ou código).
 * Depois, as mesmas funções do app: quem está online, avisos, Central, autorizações, pessoas e planos, vendas,
 * servidor e segurança, a aba Servidor (terminal) e a atualização direta assinada.
 * Os dados vêm de /api/admin/v1 pelo C++ (admin.api): o token não passa por aqui. */
(function () {
	"use strict";
	var tela = document.getElementById("tela");
	var est = null, secao = "inicio", relogio = null, conversaAberta = null, pessoaAberta = null;

	function esc(t) { return String(t == null ? "" : t).replace(/[&<>"']/g, function (c) { return { "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]; }); }
	function quando(iso) {
		if (!iso) return "";
		var d = new Date(iso), s = (Date.now() - d.getTime()) / 1000;
		if (isNaN(s)) return "";
		if (s < 60) return "agora";
		if (s < 3600) return Math.floor(s / 60) + " min";
		if (s < 86400) return Math.floor(s / 3600) + " h";
		return d.toLocaleDateString("pt-BR") + " " + d.toLocaleTimeString("pt-BR", { hour: "2-digit", minute: "2-digit" });
	}
	function api(rota, corpo) {
		return Filuna.nativo("admin.api", corpo === undefined ? { metodo: "GET", rota: rota } : { metodo: "POST", rota: rota, corpo: corpo });
	}
	function q(rota) { return encodeURIComponent(rota); }

	var SECOES = [
		["inicio", "Início"], ["online", "Quem está online"], ["avisos", "Avisos"], ["central", "Central"],
		["autorizacoes", "Autorizações"], ["pessoas", "Pessoas e planos"], ["vendas", "Vendas"], ["impressoes", "Impressões e homologação"],
		["servidor", "Servidor e segurança"], ["atualizacao", "Atualização"]
	];

	// ---------- entrada ----------
	function telaEntrada() {
		var p = est.pedido || {}, esperando = p.estado == "esperando" || p.estado == "pedindo";
		var h = '<div class="ent"><h1><span class="ad-selo">ADMIN</span> Filuna Slicer Admin</h1>';
		if (!est.conta_no_slicer) {
			h += '<p>Entre primeiro na sua conta Filuna da equipe, em Meu espaço. Depois volte aqui.</p>';
			h += '<div class="acoes"><button data-ajuda="admin.abrir_meu_espaco" class="bt" id="ir-conta">Abrir Meu espaço</button></div>';
		} else if (!esperando) {
			h += '<p>O modo administrador liga só depois que você confirmar a entrada no app Filuna Admin do seu celular.</p>';
			h += '<div class="acoes"><button data-ajuda="admin.pedir_entrada" class="bt" id="pedir">Pedir entrada</button></div>';
		} else {
			h += '<p>Confirme no app Filuna Admin: abra a notificação "Entrar no Filuna Slicer Admin?" e toque em aprovar.</p>';
			h += '<p class="dica">Sem notificação? Digite o código de 6 números que aparece no app.</p>';
			h += '<div class="cod"><input id="codigo" inputmode="numeric" maxlength="7" placeholder="000000" autocomplete="one-time-code"><button data-ajuda="admin.confirmar_codigo" class="bt" id="enviar">Confirmar</button></div>';
			h += '<p class="dica" id="falta"></p><div class="acoes"><button data-ajuda="admin.cancelar_entrada" class="bt sec pq" id="cancelar">Cancelar</button></div>';
		}
		h += '<div class="erro">' + esc(p.erro || "") + '</div></div>';
		tela.innerHTML = h;
		var b;
		if ((b = document.getElementById("ir-conta"))) b.onclick = function () { Filuna.nativo("aba.abrir", { aba: "filuna.espaco" }); };
		if ((b = document.getElementById("pedir"))) b.onclick = function () { this.disabled = true; Filuna.nativo("admin.entrar").then(mostrar, erroNaEntrada); };
		if ((b = document.getElementById("cancelar"))) b.onclick = function () { Filuna.nativo("admin.cancelar").then(atualizarEstado); };
		if ((b = document.getElementById("enviar"))) {
			var campo = document.getElementById("codigo");
			var enviar = function () { Filuna.nativo("admin.codigo", { codigo: campo.value }).catch(erroNaEntrada); };
			b.onclick = enviar;
			campo.onkeydown = function (e) { if (e.key == "Enter") enviar(); };
			campo.focus();
		}
		var falta = document.getElementById("falta");
		if (falta && p.segundos) falta.textContent = "O pedido vale por mais " + Math.ceil(p.segundos / 60) + " min.";
	}
	function erroNaEntrada(e) {
		var el = tela.querySelector(".erro");
		if (el) el.textContent = e.message;
		var b = document.getElementById("pedir");
		if (b) b.disabled = false;
	}

	// ---------- moldura ----------
	function moldura() {
		var h = '<div class="ad-app"><nav class="ad-lado"><div class="ad-marca"><span class="ad-selo">ADMIN</span><b>Filuna Slicer</b></div>';
		SECOES.forEach(function (s) { h += '<button data-ajuda="admin.secao" class="ad-item' + (s[0] == secao ? " on" : "") + '" data-s="' + s[0] + '"><span>' + esc(s[1]) + '</span><i id="cont-' + s[0] + '" hidden></i></button>'; });
		if (est.dono) h += '<button data-ajuda="admin.terminal" class="ad-item" id="terminal"><span>Terminal do servidor</span></button>';
		h += '<div class="ad-quem"><b>' + esc(est.nome) + '</b>' + esc(est.email) + (est.dono ? " · dono" : " · equipe") +
			'<br>' + esc(est.programa) + " " + esc(est.versao) + '<br><button data-ajuda="admin.sair" id="sair">Sair do modo Admin</button></div></nav><main class="ad-main" id="corpo"></main></div>';
		tela.innerHTML = h;
		tela.querySelectorAll("[data-s]").forEach(function (b) { b.onclick = function () { ir(b.getAttribute("data-s")); }; });
		var t = document.getElementById("terminal");
		if (t) t.onclick = function () { Filuna.nativo("aba.abrir", { aba: "filuna.servidor" }); };
		document.getElementById("sair").onclick = function () { Filuna.nativo("admin.sair").then(atualizarEstado); };
	}
	function ir(s) {
		secao = s; conversaAberta = null; pessoaAberta = null;
		tela.querySelectorAll("[data-s]").forEach(function (b) { b.classList.toggle("on", b.getAttribute("data-s") == s); });
		carregar();
	}
	function corpo() { return document.getElementById("corpo"); }
	function carregando(titulo, sub) { corpo().innerHTML = "<h1>" + esc(titulo) + '</h1><p class="sub">' + esc(sub || "Carregando...") + "</p>"; }
	function falhou(e) { corpo().insertAdjacentHTML("beforeend", '<p class="ruim">' + esc(e.message) + "</p>"); }
	function contador(s, n) { var i = document.getElementById("cont-" + s); if (i) { i.hidden = !n; i.textContent = n || ""; } }

	function lista(titulo, itens, vazio) {
		return '<div class="lista"><h2>' + esc(titulo) + "</h2>" + (itens.length ? itens.join("") : '<div class="vazio">' + esc(vazio) + "</div>") + "</div>";
	}
	function linha(o) {
		return '<div class="li' + (o.id ? ' clica" data-ajuda="admin.abrir_item" data-id="' + esc(o.id) : "") + '">' + (o.pt !== undefined ? '<span class="pt ' + esc(o.pt) + '"></span>' : "") +
			'<div class="t"><b>' + esc(o.titulo) + "</b>" + (o.texto ? "<div>" + esc(o.texto) + "</div>" : "") + (o.extra || "") + '</div><span class="q">' + esc(o.q || "") + "</span></div>";
	}
	function num(r, v, alerta) { return '<div class="num' + (alerta && v ? " al" : "") + '"><div class="r">' + esc(r) + '</div><div class="v">' + esc(v) + "</div></div>"; }

	// ---------- seções ----------
	var carregar = function () {
		({ inicio: inicio, online: online, avisos: avisos, central: central, autorizacoes: autorizacoes, pessoas: pessoas,
			vendas: vendas, impressoes: impressoes, servidor: servidor, atualizacao: atualizacao })[secao]();
	};

	function inicio() {
		carregando("Início", "Resumo do Filuna agora.");
		api("/painel").then(function (p) {
			contador("autorizacoes", p.autorizacoes_pendentes); contador("central", p.mensagens_nao_lidas);
			var h = "<h1>Início</h1><p class=\"sub\">Resumo do Filuna agora.</p><div class=\"grade\">" +
				num("Online agora", p.online) + num("Visitantes", p.visitantes) + num("Pessoas", p.usuarios) + num("Novas hoje", p.novos_hoje) +
				num("Novas na semana", p.novos_7d) + num("Pagantes", p.pagantes) + num("Chamados abertos", p.chamados_abertos, 1) +
				num("Mensagens não lidas", p.mensagens_nao_lidas, 1) + num("Autorizações", p.autorizacoes_pendentes, 1) +
				num("Robôs (24 h)", p.robos_24h) + num("Graves (24 h)", p.graves_24h, 1) + "</div>";
			h += lista("Últimos avisos", (p.ultimos || []).map(function (e) { return linha({ pt: e.nivel, titulo: e.titulo, texto: e.texto, q: quando(e.momento) }); }), "Nenhum aviso aberto.");
			corpo().innerHTML = h;
		}, falhou);
	}

	function online() {
		carregando("Quem está online");
		api("/online").then(function (o) {
			var u = (o.usuarios || []).map(function (x) { return linha({ pt: "ok", titulo: x.nome + " · " + x.email, texto: [x.plano, x.origem, x.pagina].filter(Boolean).join(" · "), q: quando(x.online_desde || x.visto_em) }); });
			var v = (o.visitantes || []).map(function (x) { return linha({ pt: "", titulo: [x.cidade, x.pais].filter(Boolean).join(", ") || "Visitante" + (x.celular ? " no celular" : ""), texto: [x.titulo || x.pagina, x.paginas ? x.paginas + " páginas" : "", x.filu ? "falando com a Filu" : ""].filter(Boolean).join(" · "), q: x.desde >= 60 ? Math.floor(x.desde / 60) + " min" : "agora" }); });
			var r = (o.recentes || []).map(function (x) { return linha({ titulo: x.nome + " · " + x.email, texto: x.origem, q: quando(x.visto_em) }); });
			corpo().innerHTML = "<h1>Quem está online</h1><p class=\"sub\">" + (o.usuarios || []).length + " pessoas, " + (o.visitantes || []).length +
				" visitantes e " + (o.robos || 0) + " robôs agora.</p>" + lista("Pessoas", u, "Ninguém com conta online agora.") +
				lista("Visitantes", v, "Nenhum visitante agora.") + lista("Saíram há pouco", r, "Ninguém saiu há pouco.");
		}, falhou);
	}

	function avisos() {
		carregando("Avisos");
		api("/eventos").then(function (r) {
			var itens = (r.eventos || []).map(function (e) {
				var resolver = e.resolvido_em ? '<div class="ok">Resolvido</div>' : '<div class="acoes"><button data-ajuda="admin.marcar_resolvido" class="bt sec pq" data-resolver="' + esc(e.id) + '">Marcar como resolvido</button></div>';
				return linha({ pt: e.nivel, titulo: e.titulo, texto: e.texto, q: quando(e.momento), extra: resolver });
			});
			corpo().innerHTML = '<h1>Avisos</h1><p class="sub">Os mesmos avisos do app Filuna Admin.</p>' + lista("Mais recentes", itens, "Nenhum aviso.");
			corpo().querySelectorAll("[data-resolver]").forEach(function (b) {
				b.onclick = function () { b.disabled = true; api("/eventos/" + q(b.getAttribute("data-resolver")) + "/resolver", {}).then(avisos, function (e) { b.disabled = false; falhou(e); }); };
			});
		}, falhou);
	}

	function central() {
		if (conversaAberta) return abrirConversa(conversaAberta);
		var busca = (document.getElementById("busca-central") || {}).value || "";   // antes de a tela ser trocada
		carregando("Central", "E-mail, WhatsApp e redes num lugar só.");
		api("/conversas" + (busca ? "?q=" + q(busca) : "")).then(function (r) {
			var canais = r.canais || {};
			contador("central", (r.contagens || {}).total_nao_lidas);
			var itens = (r.conversas || []).map(function (c) {
				return linha({ id: c.id, pt: c.nao_lidas ? "aviso" : "", titulo: (canais[c.canal] || c.canal) + " · " + (c.contato_nome || c.titulo || ""), texto: c.ultimo_texto, q: quando(c.ultimo_em) });
			});
			corpo().innerHTML = '<h1>Central</h1><p class="sub">E-mail, WhatsApp e redes num lugar só.</p><div class="busca"><input id="busca-central" placeholder="Procurar" value="' + esc(busca) +
				'"><button data-ajuda="admin.procurar_conversas" class="bt sec" id="procurar">Procurar</button></div>' + lista("Conversas", itens, "Nenhuma conversa.");
			document.getElementById("procurar").onclick = central;
			document.getElementById("busca-central").onkeydown = function (e) { if (e.key == "Enter") central(); };
			corpo().querySelectorAll(".li[data-id]").forEach(function (l) { l.onclick = function () { abrirConversa(l.getAttribute("data-id")); }; });
		}, falhou);
	}
	function abrirConversa(id) {
		conversaAberta = id;
		carregando("Central");
		api("/conversas/" + q(id)).then(function (r) {
			var c = r.conversa || {};
			var msgs = (r.mensagens || []).map(function (m) { return '<div class="msg' + (m.de_nos ? " nos" : "") + '">' + esc(m.texto) + "<small>" + esc(m.autor || "") + " · " + esc(quando(m.em)) + "</small></div>"; }).join("");
			corpo().innerHTML = '<h1>' + esc(c.contato_nome || c.titulo || "Conversa") + '</h1><p class="sub"><button data-ajuda="admin.voltar" class="bt sec pq" id="voltar">Voltar</button></p>' +
				'<div class="lista"><div class="msgs" id="msgs">' + (msgs || '<div class="vazio">Sem mensagens.</div>') + '</div><div class="resp"><textarea id="texto" placeholder="Escreva a resposta"></textarea><button data-ajuda="admin.responder" class="bt" id="responder">Responder</button></div></div>' +
				'<div class="acoes"><button data-ajuda="admin.assumir" class="bt sec pq" data-a="assumir">Assumir</button><button data-ajuda="admin.devolver_ia" class="bt sec pq" data-a="devolver">Devolver para a IA</button><button data-ajuda="admin.arquivar" class="bt sec pq" data-a="arquivar">Arquivar</button></div>';
			var m = document.getElementById("msgs"); m.scrollTop = m.scrollHeight;
			document.getElementById("voltar").onclick = function () { conversaAberta = null; central(); };
			document.getElementById("responder").onclick = function () {
				var t = document.getElementById("texto").value.trim();
				if (!t) return;
				var b = this; b.disabled = true;
				api("/conversas/" + q(id) + "/acao", { acao: "responder", texto: t }).then(function () { abrirConversa(id); }, function (e) { b.disabled = false; falhou(e); });
			};
			corpo().querySelectorAll("[data-a]").forEach(function (b) {
				b.onclick = function () { b.disabled = true; api("/conversas/" + q(id) + "/acao", { acao: b.getAttribute("data-a") }).then(function () { abrirConversa(id); }, function (e) { b.disabled = false; falhou(e); }); };
			});
		}, falhou);
	}

	function autorizacoes() {
		carregando("Autorizações");
		api("/autorizacoes").then(function (r) {
			var pend = 0;
			var decidir = function (prefixo, x) {
				if (x.estado != "pendente") return '<div class="dica">' + esc(x.estado) + (x.resposta ? " · " + esc(x.resposta) : "") + "</div>";
				pend++;
				return r.dono ? '<div class="acoes"><button data-ajuda="admin.aprovar" class="bt pq" data-d="' + prefixo + "/" + q(x.id) + '" data-v="aprovar">Aprovar</button><button data-ajuda="admin.recusar" class="bt sec pq" data-d="' + prefixo + "/" + q(x.id) + '" data-v="recusar">Recusar</button></div>' :
					'<div class="dica">Só o dono decide.</div>';
			};
			var ped = (r.pedidos || []).map(function (x) { return linha({ pt: x.estado == "pendente" ? "aviso" : "", titulo: x.titulo, texto: [x.origem, x.detalhe].filter(Boolean).join(" · "), q: quando(x.criado_em), extra: decidir("/autorizacoes", x) }); });
			var pai = (r.painel || []).map(function (x) { return linha({ pt: x.estado == "pendente" ? "aviso" : "", titulo: x.titulo || x.acao || "Ação no painel", texto: [x.nome, x.email, x.detalhe].filter(Boolean).join(" · "), q: quando(x.criado_em), extra: decidir("/verificacoes", x) }); });
			var rec = (r.recursos || []).map(function (x) { return linha({ titulo: x.nome + " " + (x.versao || ""), texto: [x.tipo, x.estado, x.canal].filter(Boolean).join(" · "), q: quando(x.atualizado_em) }); });
			contador("autorizacoes", pend);
			corpo().innerHTML = '<h1>Autorizações</h1><p class="sub">' + (r.dono ? "Você decide aqui ou no app." : "Pedidos que esperam o dono.") + "</p>" +
				lista("Pedidos", ped, "Nenhum pedido.") + lista("Ações no painel do site", pai, "Nenhuma ação esperando.") + lista("Paramétricos e ferramentas em teste", rec, "Nada em teste.");
			corpo().querySelectorAll("[data-d]").forEach(function (b) {
				b.onclick = function () {
					var v = b.getAttribute("data-v");
					if (v == "aprovar" && !confirm("Aprovar este pedido?")) return;
					b.disabled = true;
					api(b.getAttribute("data-d"), { decisao: v }).then(autorizacoes, function (e) { b.disabled = false; falhou(e); });
				};
			});
		}, falhou);
	}

	function pessoas() {
		if (pessoaAberta) return abrirPessoa(pessoaAberta);
		var busca = (document.getElementById("busca-pessoas") || {}).value || "";
		carregando("Pessoas e planos");
		api("/pessoas" + (busca ? "?q=" + q(busca) : "")).then(function (r) {
			var itens = (r.pessoas || []).map(function (p) {
				return linha({ id: p.id, pt: p.ativo ? "" : "grave", titulo: p.nome + " · " + p.email, texto: [p.plano || "Grátis", p.papel != "cliente" ? p.papel : "", p.ativo ? "" : "desativada"].filter(Boolean).join(" · "), q: quando(p.visto_em || p.ultimo_acesso_em || p.criado_em) });
			});
			corpo().innerHTML = '<h1>Pessoas e planos</h1><p class="sub">' + esc(r.total || 0) + ' contas.</p><div class="busca"><input id="busca-pessoas" placeholder="Nome ou e-mail" value="' + esc(busca) +
				'"><button data-ajuda="admin.procurar_pessoas" class="bt sec" id="procurar">Procurar</button></div>' + lista("Contas", itens, "Ninguém encontrado.");
			document.getElementById("procurar").onclick = pessoas;
			document.getElementById("busca-pessoas").onkeydown = function (e) { if (e.key == "Enter") pessoas(); };
			corpo().querySelectorAll(".li[data-id]").forEach(function (l) { l.onclick = function () { abrirPessoa(l.getAttribute("data-id")); }; });
		}, falhou);
	}
	function abrirPessoa(id) {
		pessoaAberta = id;
		carregando("Pessoas e planos");
		api("/pessoas/" + q(id)).then(function (p) {
			var plano = (p.assinaturas || [])[0];
			var h = "<h1>" + esc(p.nome) + '</h1><p class="sub">' + esc(p.email) + " · entrou por " + esc(p.via || "") + ' · <button data-ajuda="admin.voltar" class="bt sec pq" id="voltar">Voltar</button></p>';
			h += '<div class="grade">' + num("Plano", plano ? plano.plano + " (" + plano.estado + ")" : "Grátis") + num("Conta", p.ativo ? "Ativa" : "Desativada") +
				num("Criada", quando(p.criado_em)) + num("Aparelhos", (p.dispositivos || []).filter(function (d) { return !d.revogado; }).length) + "</div>";
			if (est.dono) {
				h += '<div class="lista"><h2>Mudar plano</h2><div class="li"><select id="plano">' + (p.planos || []).map(function (x) { return '<option value="' + esc(x.id) + '">' + esc(x.nome) + "</option>"; }).join("") +
					'</select><input id="dias" type="number" min="0" max="3650" value="30" style="width:90px"> <span class="dica" style="align-self:center">dias</span><button data-ajuda="admin.mudar_plano" class="bt" id="mudar-plano">Mudar</button></div>' +
					'<div class="li"><button data-ajuda="admin.ativar_conta" class="bt sec pq" data-a="' + (p.ativo ? "desativar" : "ativar") + '">' + (p.ativo ? "Desativar conta" : "Reativar conta") + '</button><button data-ajuda="admin.tirar_aparelhos" class="bt sec pq" data-a="sair_de_tudo">Tirar de todos os aparelhos</button></div></div>';
			}
			h += lista("Chamados", (p.chamados || []).map(function (c) { return linha({ titulo: c.assunto, texto: c.estado, q: quando(c.atualizado_em || c.criado_em) }); }), "Nenhum chamado.");
			h += lista("Aparelhos do Filuna Slicer", (p.dispositivos || []).map(function (d) { return linha({ pt: d.revogado ? "grave" : "ok", titulo: d.nome, q: quando(d.visto_em || d.criado_em) }); }), "Nenhum aparelho.");
			h += lista("Histórico", (p.auditoria || []).slice(0, 20).map(function (a) { return linha({ titulo: a.acao, texto: a.detalhe, q: quando(a.momento) }); }), "Nada registrado.");
			corpo().innerHTML = h;
			document.getElementById("voltar").onclick = function () { pessoaAberta = null; pessoas(); };
			var mp = document.getElementById("mudar-plano");
			if (mp) mp.onclick = function () {
				var plano = document.getElementById("plano").value, dias = parseInt(document.getElementById("dias").value, 10) || 0;
				if (!confirm("Mudar o plano de " + p.nome + "?")) return;
				mp.disabled = true;
				api("/pessoas/" + q(id) + "/plano", { plano: plano, dias: dias }).then(function () { abrirPessoa(id); }, function (e) { mp.disabled = false; falhou(e); });
			};
			corpo().querySelectorAll("[data-a]").forEach(function (b) {
				b.onclick = function () {
					if (!confirm(b.textContent + "?")) return;
					b.disabled = true;
					api("/pessoas/" + q(id) + "/acao", { acao: b.getAttribute("data-a") }).then(function () { abrirPessoa(id); }, function (e) { b.disabled = false; falhou(e); });
				};
			});
		}, falhou);
	}

	// Estatística das impressões que o Filuna enviou e acompanhou, com o selo da homologação automática (site: estatistica_impressao.py)
	function impressoes() {
		carregando("Impressões e homologação");
		api("/estatistica-impressao").then(function (r) {
			var t = r.total || {};
			var h = '<h1>Impressões e homologação</h1><p class="sub">Só o que o Filuna enviou e acompanhou.</p><div class="grade">' +
				num("Impressões", t.total || 0) + num("Terminaram", t.concluidas || 0) + num("Falharam", t.falhas || 0, 1) +
				num("Sucesso", t.sucesso_pct == null ? "—" : t.sucesso_pct + "%") + "</div>";
			h += lista("Por modelo", (r.modelos || []).map(function (m) {
				return linha({ pt: m.falhas ? "aviso" : "ok", titulo: m.modelo + (m.homologacao ? " · " + m.homologacao : ""),
					texto: m.total + " impressões · " + m.concluidas + " terminaram · " + m.falhas + " falharam · " + m.canceladas + " canceladas · sucesso " +
						(m.sucesso_pct == null ? "—" : m.sucesso_pct + "%") + " · nota " + (m.nota_media == null ? "—" : m.nota_media) +
						(m.ultimas_falhas && m.ultimas_falhas.length ? " · última falha: " + m.ultimas_falhas[0].resumo : ""),
					q: m.clientes + (m.clientes == 1 ? " cliente" : " clientes") });
			}), "Nenhuma impressão acompanhada ainda.");
			corpo().innerHTML = h;
		}, falhou);
	}

	function vendas() {
		carregando("Vendas");
		api("/negocio").then(function (n) {
			var dinheiro = function (v, m) {
				var x = Number(v || 0), c = String(m || "").toUpperCase();
				// pedido em moeda nova (expansão §3.10): formato do país pela ponte; real e dólar como antes
				if (c && c != "USD" && c != "BRL" && window.Filuna && Filuna.moedaValida && Filuna.moedaValida(c)) return Filuna.formatarMoeda(x, c);
				return (m == "USD" ? "US$ " : "R$ ") + x.toFixed(2).replace(".", ",");
			};
			var h = '<h1>Vendas</h1><p class="sub">Assinaturas, loja e Farm.</p><div class="grade">' +
				(n.por_plano || []).map(function (p) { return num(p.nome, p.n); }).join("") + "</div>";
			h += lista("Assinaturas", (n.assinaturas || []).slice(0, 30).map(function (a) { return linha({ titulo: a.nome + " · " + a.plano, texto: [a.email, a.estado, a.provedor, a.ciclo].filter(Boolean).join(" · "), q: quando(a.criada_em) }); }), "Nenhuma assinatura paga.");
			h += lista("Pedidos da loja", (n.loja || []).map(function (p) { return linha({ titulo: "#" + p.numero + " · " + p.cliente_nome, texto: dinheiro(p.total, p.moeda) + " · " + p.estado, q: quando(p.criado_em) }); }), "Nenhum pedido.");
			h += lista("Pedidos da Farm", (n.farm || []).map(function (p) { return linha({ titulo: "#" + p.numero + " · " + p.nome, texto: [p.cliente, p.estado].filter(Boolean).join(" · "), q: quando(p.criado_em) }); }), "Nenhum pedido.");
			h += lista("Cupons", (n.cupons || []).map(function (c) { return linha({ pt: c.ativo ? "ok" : "", titulo: c.codigo, texto: (c.usos || 0) + " de " + (c.limite || "sem limite") + " usos" + (c.vence ? " · vence " + c.vence : ""), q: "" }); }), "Nenhum cupom.");
			corpo().innerHTML = h;
		}, falhou);
	}

	function servidor() {
		carregando("Servidor e segurança");
		Promise.all([api("/servidor"), api("/robos").catch(function () { return {}; }), api("/aparelhos").catch(function () { return {}; })]).then(function (r) {
			var s = r[0], d = s.disco || {}, m = s.memoria || {};
			var h = '<h1>Servidor e segurança</h1><p class="sub">Versão do site ' + esc(s.versao_site || "") + "</p><div class=\"grade\">" +
				num("Disco usado", (d.usado_pct || 0) + "%", d.usado_pct > 85) + num("Memória usada", (m.usado_pct || 0) + "%", m.usado_pct > 85) +
				num("Carga", (s.carga || [])[0]) + num("Ligado há", Math.round(s.ligado_ha_h || 0) + " h") + num("Graves (24 h)", s.eventos_graves_24h, 1) +
				num("Robôs (24 h)", s.robos_24h) + num("Logins errados (1 h)", s.logins_falhos_1h, 1) + "</div>";
			h += lista("Serviços", Object.keys(s.servicos || {}).map(function (k) { var ok = s.servicos[k] == "active"; return linha({ pt: ok ? "ok" : "grave", titulo: k, texto: ok ? "funcionando" : s.servicos[k], q: "" }); }), "Sem informação.");
			var ap = (r[2].aparelhos || []).map(function (a) {
				var este = a.id == r[2].este;
				return linha({ pt: a.revogado ? "grave" : "ok", titulo: (a.aparelho || "App Filuna Admin") + (este ? " (este programa)" : ""), texto: [a.nome, a.ip].filter(Boolean).join(" · "), q: quando(a.visto_em || a.criado_em),
					extra: a.revogado || este ? "" : '<div class="acoes"><button data-ajuda="admin.tirar_acesso" class="bt sec pq" data-rev="' + esc(a.id) + '">Tirar o acesso</button></div>' });
			});
			h += lista("Aparelhos com acesso de administrador", ap, "Nenhum aparelho.");
			h += lista("Robôs barrados", (r[1].robos || []).slice(0, 30).map(function (x) { return linha({ titulo: x.detalhe, q: quando(x.momento) }); }), "Nenhum robô barrado.");
			if (est.dono) h += '<div class="acoes"><button data-ajuda="admin.terminal" class="bt sec" id="abrir-terminal">Abrir o Terminal do servidor</button></div>';
			corpo().innerHTML = h;
			var t = document.getElementById("abrir-terminal");
			if (t) t.onclick = function () { Filuna.nativo("aba.abrir", { aba: "filuna.servidor" }); };
			corpo().querySelectorAll("[data-rev]").forEach(function (b) {
				b.onclick = function () {
					if (!confirm("Tirar o acesso de administrador deste aparelho?")) return;
					b.disabled = true;
					api("/aparelhos/" + q(b.getAttribute("data-rev")) + "/revogar", {}).then(servidor, function (e) { b.disabled = false; falhou(e); });
				};
			});
		}, falhou);
	}

	// ---------- atualização direta (assinada) ----------
	function atualizacao() {
		var a = est.atualizacao || {}, e = a.estado || "nao_verificada", h = '<h1>Atualização</h1><p class="sub">Esta instalação: ' + esc(est.programa) + " " + esc(est.versao) +
			(est.build ? " (" + esc(est.build) + ")" : "") + "</p>";
		var txt = {
			nao_verificada: "Toque em procurar para ver se há versão nova do Filuna Slicer Admin.",
			verificando: "Procurando a versão nova...",
			nenhuma: "Nenhuma versão nova publicada.",
			atual: "Você já está na versão mais nova (" + (a.versao || "") + ").",
			antiga: "A versão publicada (" + (a.versao || "") + ") é mais antiga que esta. Nada a fazer.",
			disponivel: "Versão " + (a.versao || "") + " disponível. A assinatura confere.",
			baixando: "Baixando a versão " + (a.versao || "") + "...",
			pronta: "Versão " + (a.versao || "") + " baixada e conferida. Pronta para trocar.",
			erro: a.erro || "Não deu certo."
		}[e] || e;
		h += '<div class="lista"><div class="li"><span class="pt ' + (e == "erro" ? "grave" : e == "pronta" || e == "disponivel" ? "aviso" : "ok") + '"></span><div class="t"><b>' + esc(txt) + "</b>" +
			(e == "baixando" ? '<div class="barra"><i id="progresso" style="width:0%"></i></div>' : "") +
			'<div class="dica">Só versões assinadas pela Filuna são aceitas. A versão de agora fica guardada para voltar.</div></div></div></div><div class="acoes">';
		if (e != "verificando" && e != "baixando") h += '<button data-ajuda="admin.procurar_versao" class="bt sec" id="procurar">Procurar versão nova</button>';
		if (e == "disponivel") h += '<button data-ajuda="admin.baixar_versao" class="bt" id="baixar">Baixar e conferir</button>';
		if (e == "pronta") h += '<button data-ajuda="admin.trocar_versao" class="bt lar" id="trocar">Trocar para a versão ' + esc(a.versao) + "</button>";
		if (est.anterior) h += '<button data-ajuda="admin.voltar_versao" class="bt sec" id="voltar-versao">Voltar para a versão anterior</button>';
		h += "</div>";
		corpo().innerHTML = h;
		var b;
		if ((b = document.getElementById("procurar"))) b.onclick = function () { Filuna.nativo("admin.versao.ver").catch(falhou); };
		if ((b = document.getElementById("baixar"))) b.onclick = function () { var b2 = this; b2.disabled = true; Filuna.nativo("admin.versao.baixar").catch(function (e) { b2.disabled = false; falhou(e); }); };
		if ((b = document.getElementById("trocar"))) b.onclick = function () { Filuna.nativo("admin.versao.trocar").catch(falhou); };
		if ((b = document.getElementById("voltar-versao"))) b.onclick = function () { Filuna.nativo("admin.versao.voltar").catch(falhou); };
	}

	// ---------- estado ----------
	function mostrar(e) {
		var antes = est && est.ligado;
		est = e || {};
		if (!est.ligado) {
			if (relogio) { clearInterval(relogio); relogio = null; }
			return telaEntrada();
		}
		if (!antes) {
			moldura();
			carregar();
			relogio = setInterval(function () { if (secao == "inicio" || secao == "online") carregar(); }, 30000);
		} else if (secao == "atualizacao") atualizacao();
	}
	function atualizarEstado() { return Filuna.nativo("admin.estado").then(mostrar, function (e) { tela.innerHTML = '<div class="ent"><h1>Filuna Slicer Admin</h1><p class="ruim">' + esc(e.message) + "</p></div>"; }); }

	Filuna.ouvir("admin.estado", mostrar);
	Filuna.ouvir("admin.progresso", function (p) { var i = document.getElementById("progresso"); if (i) i.style.width = (p.feito || 0) + "%"; });
	Filuna.ouvir("conta", function () { atualizarEstado(); }); // trocou a conta do Slicer: o modo Admin desliga
	Filuna.iniciar().then(atualizarEstado, atualizarEstado);
})();
