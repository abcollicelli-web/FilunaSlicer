// 2.5.107, item 4 (tela Dispositivo › impressora › "Diagnosticar"): confere a conexão da impressora com este computador
// e diz a causa provável em palavras simples. Só roda quando o cliente clica. Cada "Corrigir" é uma ação da lista
// fechada do programa (perfil certo, refazer a conexão, ajuste da hora, baixar o módulo da marca de novo); o programa
// recusa qualquer outra (FilunaDispositivos::corrigir).
// Item 4b (chave "suporte_proposta"): com a permissão do cliente, o diagnóstico vai para a equipe Filuna pela mesma
// conversa de suporte do programa. A equipe só pode propor uma correção da mesma lista fechada; o cliente vê
// "Aceitar" ou "Recusar" e nada roda sem o clique dele. Não há comando livre, terminal, tela remota nem arquivos.
var DiagConexao = (function () {
	var E = Filuna.esc;
	var CSS = '<style id="dcCss">.dc{padding:18px 32px 40px;max-width:900px}.dc h1{font-size:26px;font-weight:800;margin:6px 0 2px}' +
		'.dc-sub{color:var(--ink2);font-size:14px;margin-bottom:16px}.dc-card{background:#fff;border:1px solid var(--line);border-radius:18px;padding:14px 16px;margin-bottom:14px}' +
		'.dc-card h3{font-size:16px;margin:0 0 6px}.dc-card p{color:var(--ink2);font-size:13.5px;margin:2px 0 10px}' +
		'.dc-causa{border-radius:16px;padding:14px 16px;margin-bottom:14px;background:#FFF6EF;border:1px solid #F3C3A5}.dc-causa.ok{background:var(--good-bg);border-color:#BFE3CC}' +
		'.dc-causa b{display:block;font-size:16px}.dc-causa span{color:var(--ink2);font-size:14px}' +
		'.dc-item{display:flex;gap:12px;align-items:center;padding:10px 0;border-top:1px solid var(--line)}.dc-item:first-of-type{border-top:0}' +
		'.dc-ic{flex:none;width:28px;height:28px;border-radius:50%;display:flex;align-items:center;justify-content:center;font-weight:800;font-size:14px}' +
		'.dc-ic.sim{background:var(--good-bg);color:var(--good)}.dc-ic.nao{background:#FDE8DF;color:var(--warn)}.dc-ic.info{background:var(--side);color:var(--ink2)}' +
		'.dc-item>div{flex:1;min-width:0}.dc-item b{display:block;font-size:14px}.dc-item span{color:var(--ink2);font-size:13px}' +
		'.dc-msg{margin-top:10px;font-size:13.5px;border-radius:12px;padding:8px 12px;background:var(--side)}.dc-msg.erro{background:#FDE8DF;color:var(--warn)}.dc-msg.ok{background:var(--good-bg);color:var(--good)}' +
		'.dc-prop{border:1px solid var(--magenta);border-radius:14px;padding:12px;margin-top:10px}.dc-prop .t{font-weight:700}.dc-prop p{margin:4px 0 10px}' +
		'.dc-linha{display:flex;gap:8px;flex-wrap:wrap;align-items:center}</style>';
	var ROTULO = { perfil: "Usar o perfil certo desta impressora", reconectar: "Refazer a conexão com a impressora",
		relogio: "Abrir o ajuste de data e hora do computador", modulo: "Baixar de novo a conexão da marca" };
	var st = {}; // por impressora (dev_id)

	function de(dev) { return st[dev] || (st[dev] = { r: null, rodando: false, erro: "", corrigindo: "", msg: "", msgErro: false,
		envio: "", enviando: false, enviado: false, envioErro: "", props: null, propsLidas: false, propMsg: "" }); }
	function devDe(u) { return (u.viva && u.viva.dev_id) || ""; }

	function rodar(dev, redesenhar) {
		var s = de(dev);
		s.rodando = true; s.erro = ""; s.msg = ""; s.enviado = false; s.envio = "";
		redesenhar();
		Filuna.nativo("diagnosticar.rodar", { dev_id: dev }).then(function (r) { s.r = r; }, function (e) { s.erro = (e && (e.erro || e.message)) || "Não deu para diagnosticar agora. Tente de novo."; })
			.then(function () { s.rodando = false; redesenhar(); });
	}

	function corrigir(dev, correcao, redesenhar) {
		var s = de(dev);
		s.corrigindo = correcao; s.msg = ""; s.msgErro = false;
		redesenhar();
		return Filuna.nativo("diagnosticar.corrigir", { dev_id: dev, correcao: correcao }).then(function (r) {
			if (r && r.erro) throw { erro: r.erro };
			if (r && r.andamento) { s.msg = "Baixando a conexão da marca…"; return { ok: true, andamento: true }; }
			s.corrigindo = "";
			s.msg = (r && r.aviso) || "Pronto. Toque em Diagnosticar de novo para conferir.";
			return { ok: true };
		}, function (e) { throw { erro: (e && (e.erro || e.message)) || "Não deu para corrigir agora." }; }).then(function (x) { redesenhar(); return x; },
			function (e) { s.corrigindo = ""; s.msg = e.erro; s.msgErro = true; redesenhar(); return { ok: false, erro: e.erro }; });
	}

	// andamento do download do módulo (correção "modulo")
	Filuna.ouvir("diagnosticar.progresso", function (p) {
		var s = st[p && p.dev_id];
		if (!s) return;
		if (p.erro || p.ok === false) { s.corrigindo = ""; s.msg = "Não deu para baixar a conexão da marca agora. Confira a internet e tente de novo."; s.msgErro = true; }
		else if (p.ok) { s.corrigindo = ""; s.msg = "Pronto, a conexão da marca foi baixada de novo. Toque em Diagnosticar de novo para conferir."; s.msgErro = false; }
		if (DiagConexao._redesenhar) DiagConexao._redesenhar();
	});

	function lerPropostas(dev, redesenhar) {
		var s = de(dev);
		if (!Filuna.chave("suporte_proposta") || s.propsLidas) return;
		s.propsLidas = true;
		Filuna.api("GET", "/suporte/propostas?dev_id=" + encodeURIComponent(dev)).then(function (r) { s.props = (r && r.propostas) || []; redesenhar(); }, function () { s.props = []; });
	}

	function enviar(dev, redesenhar) {
		var s = de(dev);
		if (!s.r) return;
		s.enviando = true; s.envioErro = ""; redesenhar();
		var r = s.r, corpo = { dev_id: dev, nome: r.nome || "", causa: r.causa || {}, itens: r.itens || [], quando: r.quando || 0,
			versao: (Filuna.versao && Filuna.versao()) || "" };
		Filuna.api("POST", "/suporte/diagnostico", corpo).then(function () { s.enviado = true; s.envio = ""; },
			function (e) { s.envioErro = (e && e.status === 0) ? "Sem conexão com a internet. Tente de novo daqui a pouco." : "Não deu para mandar agora. Tente de novo."; })
			.then(function () { s.enviando = false; redesenhar(); });
	}

	function responder(dev, p, aceitar, redesenhar) {
		var s = de(dev);
		p._respondendo = true; s.propMsg = ""; redesenhar();
		var feito = aceitar ? corrigir(dev, p.correcao, redesenhar) : Promise.resolve({ ok: true });
		feito.then(function (res) {
			return Filuna.api("POST", "/suporte/propostas/" + encodeURIComponent(p.id) + "/responder", { aceitar: !!aceitar, resultado: aceitar ? (res.ok ? (res.andamento ? "andamento" : "ok") : "falhou") : "" })
				.then(function () { p.estado = aceitar ? "aceita" : "recusada"; s.propMsg = aceitar ? (res.ok ? "Você aceitou a correção. A equipe Filuna vê o resultado." : "Você aceitou, mas a correção não deu certo. A equipe Filuna vê o resultado.") : "Você recusou. Nada mudou no seu programa."; },
					function () { p.estado = aceitar ? "aceita" : "recusada"; s.propMsg = "Sua resposta não chegou à equipe agora, mas valeu aqui no seu programa."; });
		}).then(function () { p._respondendo = false; redesenhar(); });
	}

	function itemHtml(i, s) {
		var ic = i.ok === true ? '<div class="dc-ic sim">✓</div>' : i.ok === false ? '<div class="dc-ic nao">!</div>' : '<div class="dc-ic info">i</div>';
		var bt = i.ok === false && i.correcao && ROTULO[i.correcao] ?
			'<button data-ajuda="diagnostico.conexao_corrigir" class="btn peq" data-corrigir="' + E(i.correcao) + '" title="' + E(ROTULO[i.correcao]) + '"' + (s.corrigindo ? " disabled" : "") + ">" +
			(s.corrigindo == i.correcao ? '<span class="spin"></span> Corrigindo…' : "Corrigir") + "</button>" : "";
		return '<div class="dc-item">' + ic + "<div><b>" + E(i.titulo || "") + "</b><span>" + E(i.detalhe || "") +
			(bt ? " <em style=\"font-style:normal;color:var(--muted)\">(" + E(ROTULO[i.correcao]) + ")</em>" : "") + "</span></div>" + bt + "</div>";
	}

	function equipeHtml(dev, s) {
		if (!Filuna.chave("suporte_proposta")) return "";
		var h = '<div class="dc-card"><h3>Pedir ajuda à equipe Filuna</h3>';
		if (s.r) {
			if (s.enviado) h += '<div class="dc-msg ok">Enviado. A equipe Filuna responde na conversa de suporte do Filuna e pode propor uma correção aqui.</div>';
			else if (s.envio == "confirmar") h += "<p>Vai só o que aparece nesta tela: o nome e o modelo da impressora, o endereço dela na sua rede e cada resultado. Nenhum arquivo do seu computador vai junto.</p>" +
				'<div class="dc-linha"><button data-ajuda="diagnostico.conexao_mandar" class="btn primario" id="dcConfirmar"' + (s.enviando ? " disabled" : "") + ">" + (s.enviando ? '<span class="spin"></span> Mandando…' : "Mandar para a equipe") + '</button><button data-ajuda="diagnostico.conexao_nao_mandar" class="btn" id="dcCancelar">Não mandar</button></div>';
			else h += "<p>Se a causa não resolveu, você pode mandar este diagnóstico para a equipe Filuna. A equipe não mexe no seu computador: ela só pode propor uma das correções acima, e você aceita ou recusa.</p>" +
				'<button data-ajuda="diagnostico.conexao_enviar" class="btn" id="dcEnviar">Mandar o diagnóstico para a equipe Filuna</button>';
			if (s.envioErro) h += '<div class="dc-msg erro">' + E(s.envioErro) + "</div>";
		} else h += "<p>Faça o diagnóstico primeiro. Depois você pode mandar o resultado para a equipe Filuna.</p>";
		(s.props || []).forEach(function (p, k) {
			if (!p || !ROTULO[p.correcao]) return; // só a lista fechada aparece
			var resp = p.estado && p.estado != "pendente";
			h += '<div class="dc-prop"><div class="t">A equipe Filuna propõe: ' + E(ROTULO[p.correcao]) + "</div>" + (p.texto ? "<p>" + E(p.texto) + "</p>" : "<p></p>") +
				(resp ? '<div class="dc-msg">' + (p.estado == "aceita" ? "Você aceitou esta correção." : "Você recusou esta correção.") + "</div>" :
					'<div class="dc-linha"><button data-ajuda="diagnostico.proposta_aceitar" class="btn primario" data-aceitar="' + k + '"' + (p._respondendo || s.corrigindo ? " disabled" : "") + '>Aceitar</button><button data-ajuda="diagnostico.proposta_recusar" class="btn" data-recusar="' + k + '"' + (p._respondendo ? " disabled" : "") + ">Recusar</button></div>") + "</div>";
		});
		if (s.propMsg) h += '<div class="dc-msg">' + E(s.propMsg) + "</div>";
		return h + "</div>";
	}

	function desenhar(app, u, voltar, redesenhar) {
		DiagConexao._redesenhar = redesenhar;
		var dev = devDe(u), s = de(dev);
		if (dev) lerPropostas(dev, redesenhar);
		var h = (document.getElementById("dcCss") ? "" : CSS) + '<div class="dc">' + FilunaVoltar.html("Voltar à impressora", { id: "dcVoltar" }) +
			"<h1>Diagnosticar a conexão</h1><div class=\"dc-sub\">" + E(u.nome || "") + " · O Filuna confere a rede, a porta da marca, o firmware, o perfil, o relógio do computador e o espaço livre. Nada muda sem o seu clique.</div>";
		if (!dev) h += '<div class="dc-card"><p>Esta impressora ainda não está ligada a este computador, então não há conexão para conferir.</p></div>';
		else if (s.rodando) h += '<div class="dc-card"><span class="spin"></span> Conferindo a conexão… pode levar alguns segundos.</div>';
		else if (!s.r) h += '<div class="dc-card"><p>Toque para o Filuna conferir a conexão desta impressora. O diagnóstico só lê; nada é alterado.</p><button data-ajuda="diagnostico.conexao_rodar" class="btn primario" id="dcRodar">Diagnosticar</button>' +
			(s.erro ? '<div class="dc-msg erro">' + E(s.erro) + "</div>" : "") + "</div>";
		else {
			var c = s.r.causa || {}, tudoOk = !(s.r.itens || []).some(function (i) { return i.ok === false; });
			h += '<div class="dc-causa' + (tudoOk ? " ok" : "") + '"><b>' + (tudoOk ? "Tudo certo" : "Causa provável: " + E(c.titulo || "")) + "</b><span>" + E(c.detalhe || "") + "</span></div>" +
				'<div class="dc-card">' + (s.r.itens || []).map(function (i) { return itemHtml(i, s); }).join("") +
				(s.msg ? '<div class="dc-msg' + (s.msgErro ? " erro" : "") + '">' + E(s.msg) + "</div>" : "") +
				'<div class="dc-linha" style="margin-top:12px"><button data-ajuda="diagnostico.conexao_rodar" class="btn" id="dcRodar"' + (s.corrigindo ? " disabled" : "") + ">Diagnosticar de novo</button></div></div>";
		}
		h += equipeHtml(dev, s) + "</div>";
		app.innerHTML = h;
		function q(id) { return document.getElementById(id); }
		q("dcVoltar").onclick = voltar;
		if (q("dcRodar")) q("dcRodar").onclick = function () { rodar(dev, redesenhar); };
		if (q("dcEnviar")) q("dcEnviar").onclick = function () { s.envio = "confirmar"; redesenhar(); };
		if (q("dcCancelar")) q("dcCancelar").onclick = function () { s.envio = ""; redesenhar(); };
		if (q("dcConfirmar")) q("dcConfirmar").onclick = function () { enviar(dev, redesenhar); };
		app.querySelectorAll("[data-corrigir]").forEach(function (b) { b.onclick = function () { corrigir(dev, b.dataset.corrigir, redesenhar); }; });
		app.querySelectorAll("[data-aceitar]").forEach(function (b) { b.onclick = function () { responder(dev, s.props[+b.dataset.aceitar], true, redesenhar); }; });
		app.querySelectorAll("[data-recusar]").forEach(function (b) { b.onclick = function () { responder(dev, s.props[+b.dataset.recusar], false, redesenhar); }; });
	}

	// a tela volta a ler as propostas cada vez que é aberta
	function abrir(u) { var s = de(devDe(u)); s.propsLidas = false; }

	return { desenhar: desenhar, abrir: abrir, _redesenhar: null };
})();
