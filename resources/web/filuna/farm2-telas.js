/* Farm novo no Slicer: as mesmas telas do site (templates farm2/*.html), em cartões, com imagem e alvos de toque.
 * Troca só o desenho das quatro telas; dados, rotas e ações são os de farm-app.js e farm-pedido.js. */
(function () {
"use strict";
var T = window.FarmTelas; if (!T) return;
var E = T.E, horas = T.horas, g = T.g, cm = T.cm, quando = T.quando, pl = T.pl_, botao = T.botao, foto = T.foto, cor = T.cor;
var SITE = "https://filuna3d.com";
var P = { mais: '<path d="M12 5v14M5 12h14"/>', imp: '<rect x="4" y="3" width="16" height="18" rx="3"/><path d="M4 9h16M9 14h6M12 14v4"/>',
	caixa: '<path d="M12 3 3 7.5v9L12 21l9-4.5v-9L12 3Z"/><path d="M3 7.5 12 12l9-4.5M12 12v9"/>', bobina: '<circle cx="12" cy="12" r="9"/><circle cx="12" cy="12" r="3"/>',
	sino: '<path d="M6 16V11a6 6 0 1 1 12 0v5l2 2H4l2-2Z"/><path d="M10 21h4"/>', check: '<path d="m5 12 5 5 9-10"/>', erro: '<path d="M12 3 2 20h20L12 3Z"/><path d="M12 10v4M12 17v.5"/>',
	camera: '<rect x="3" y="6" width="13" height="12" rx="3"/><path d="m16 10 5-3v10l-5-3"/>', lapis: '<path d="M4 20h4L20 8l-4-4L4 16v4Z"/>' };
function ic(n) { return '<svg class="f2-i" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">' + (P[n] || '<circle cx="12" cy="12" r="9"/>') + "</svg>"; }
function chipImp(i, estados) { var c = { imprimindo: "mag", limpar_mesa: "viol", pausada: "warn", offline: "" }[i.estado]; if (c === undefined) c = "ok"; return '<span class="f2-chip sobre ' + c + '">' + E((estados || {})[i.estado] || i.estado) + "</span>"; }
function situacao(s) { return { pronta: '<span class="f2-chip ok">Pronta</span>', imprimindo: '<span class="f2-chip mag">Imprimindo</span>', ausente: '<span class="f2-chip warn">Falta cor</span>', falhou: '<span class="f2-chip bad">Erro</span>', fila: '<span class="f2-chip">Na fila</span>' }[s] || ""; }
function chipTrab(f, bloq) {
	if (f.estado == "bloqueado") return '<span class="f2-chip warn">' + E((bloq || {})[f.bloqueio] || "Aguardando correção") + "</span>";
	if (f.estado == "imprimindo") return '<span class="f2-chip mag">Imprimindo ' + Math.round(f.progresso || 0) + "%</span>";
	return { concluido: '<span class="f2-chip ok">Concluída</span>', falhou: '<span class="f2-chip bad">Falhou</span>', enviado: '<span class="f2-chip mag">Enviada ao Slicer</span>' }[f.estado] || '<span class="f2-chip">Na fila</span>';
}
function carretel(hex, pct, gr) { return '<span class="f2-carretel' + (gr ? " g" : "") + '" style="--c:' + E(hex || "#D9D1C5") + ";--p:" + Math.max(0, Math.min(100, Math.round(pct || 0))) + '"></span>'; }
function capa(i) { return i.capa ? '<img class="capa" src="' + E(SITE + i.capa) + '" alt="' + E(i.modelo_nome || "Impressora") + '" loading="lazy" onerror="this.remove()">' : '<span class="f2-imp-sem">' + ic("imp") + "</span>"; }
function erro(msg) { return msg ? '<div class="f2-card f2-erro" role="alert">' + ic("erro") + "<span>" + E(msg) + "</span></div>" : ""; }
function grupo(c) { return E((c || "#000000").replace("#", "").toUpperCase()); }

function cartaoImp(i, d) {
	var t = i.trabalho, ruim = i.estado == "pausada" || (t && t.estado == "falhou");
	var h = '<article class="f2-card f2-imp' + (ruim ? " erro" : "") + '"><a class="f2-imp-foto" href="/farm/impressoras/' + E(i.id) + '" aria-label="Abrir ' + E(i.nome) + '">' + capa(i) + chipImp(i, d.estados) + "</a>" +
		'<div class="f2-imp-corpo"><div><b class="f2-nome">' + E(i.nome) + "</b><small>" + E(i.modelo_nome || "Impressora") + " · mesa " + cm(i.mesa_w) + " × " + cm(i.mesa_d) + " cm</small></div>" +
		'<div class="f2-job">' + foto(t ? t.peca_id : null, t ? t.cor_hex : "") + "<div>" +
		(t ? "<b>" + E(t.descricao) + "</b><small>mesa " + t.numero + " de " + t.total + " · " + t.quantidade + " peça" + pl(t.quantidade, "", "s") + " · projeto #" + E(t.pedido_numero) + "</small>"
			: i.na_fila ? "<b>" + i.na_fila + " mesa" + pl(i.na_fila, "", "s") + " esperando</b><small>" + horas(i.carga_s) + " de impressão</small>" : "<b>Livre</b><small>Sem peça dessa cor na fila</small>") + "</div></div>";
	if (t && (i.estado == "imprimindo" || i.estado == "pausada")) h += '<div class="f2-barra"><i style="width:' + Math.round(t.progresso || 0) + '%"></i></div><div class="f2-prog"><span>' + Math.round(t.progresso || 0) + "%</span><span>resta " + horas(t.resta_s || 0) + "</span></div>";
	h += '<div class="f2-slots" aria-label="Bobinas na impressora">';
	(i.slots || []).forEach(function (s) { h += '<span class="f2-slot' + (s.material ? "" : " vazio") + '" title="' + E(s.material ? s.material + " " + (s.cor_nome || "") : "Posição " + s.posicao + " vazia") + '"><i style="background:' + E(s.cor_hex || "transparent") + '"></i><small>' + (s.bobina_id ? g(s.restante_g) : s.material ? E(s.material) : "vazia") + "</small></span>"; });
	return h + '</div><div class="f2-acoes">' + (i.estado == "limpar_mesa" ? botao("mesa_limpa", "Mesa limpa", { impressora_id: i.id }, "f2-btn pri") : "") + '<a class="f2-btn" href="/farm/impressoras/' + E(i.id) + '">' + ic("camera") + "Abrir</a></div></div></article>";
}

function vPainel(d) {
	var lim = d.lim, kpi = d.kpi;
	var h = '<div class="f2"><header class="f2-topo"><div><h1>Farm</h1><p>Plano ' + E(lim.plano) + " · " + kpi.total + " de " + lim.farm_impressoras + " impressora" + pl(lim.farm_impressoras, "", "s") + ' · <span class="f2-on">Filuna Slicer ligado</span></p></div>' +
		(lim.farm_impressoras ? '<a class="f2-btn pri grande" href="/farm/novo">' + ic("mais") + "Imprimir na Farm</a>" : "") + "</header>";
	if (!lim.farm_impressoras) return h + T.sem_plano(lim) + "</div>";
	var pj = d.projetos || [], av = d.avisos || [], gasto = 0, previsto = 0, resta = 0, prontas = 0, total = 0;
	pj.forEach(function (p) { gasto += p.gasto_g || 0; previsto += p.previsto_g || 0; resta = Math.max(resta, p.resta_s || 0); prontas += p.prontas || 0; total += p.total || 0; });
	h += '<section class="f2-kpis" aria-label="Resumo">' +
		'<a class="f2-kpi" href="#impressoras"><span class="f2-sq c-mag">' + ic("imp") + "</span><div><small>Imprimindo</small><b>" + kpi.imprimindo + " de " + kpi.total + "</b><small>" + (resta ? "resta " + horas(resta) : "nada rodando") + "</small></div></a>" +
		'<a class="f2-kpi" href="#projetos"><span class="f2-sq c-azul">' + ic("caixa") + "</span><div><small>Projetos</small><b>" + pj.length + " na fila</b><small>" + prontas + " de " + total + " peças prontas</small></div></a>" +
		'<a class="f2-kpi" href="#filamento"><span class="f2-sq c-amb">' + ic("bobina") + "</span><div><small>Filamento</small><b>" + (gasto ? g(gasto) : "0 g") + "</b><small>de " + (previsto ? g(previsto) : "0 g") + " previstos</small></div></a>" +
		'<a class="f2-kpi' + (av.length ? " urgente" : "") + '" href="#precisa"><span class="f2-sq ' + (av.length ? "c-bad" : "c-ok") + '">' + ic("sino") + "</span><div><small>Precisa de você</small><b>" + av.length + "</b><small>" + (av.length ? "resolva agora" : "tudo em ordem") + "</small></div></a></section>";
	if (av.length) {
		h += '<section class="f2-sec" id="precisa"><h2>Precisa de você</h2><div class="f2-grade larga">';
		av.forEach(function (a) {
			var tr = a.trabalho || {};
			h += '<article class="f2-card f2-aviso"><span class="f2-sq ' + (a.tipo == "falhou" ? "c-bad" : a.tipo == "limpar" ? "c-ok" : "c-amb") + '">' + ic(a.tipo == "falhou" ? "erro" : a.tipo == "limpar" ? "check" : "bobina") + '</span><div class="f2-aviso-txt"><b>' + E(a.titulo) + "</b><p>" + E(a.texto) + '</p></div><div class="f2-acoes">';
			if (a.tipo == "limpar") h += botao("mesa_limpa", "Mesa limpa", { impressora_id: a.impressora_id }, "f2-btn pri");
			else if (a.tipo == "falhou") h += botao("repetir", "Repetir", { trabalho_id: tr.id }, "f2-btn pri");
			else if (a.tipo == "falta_cor" && a.pedido_id) h += '<a class="f2-btn pri" href="/farm/pedidos/' + E(a.pedido_id) + "?passo=6&grupo=" + grupo(tr.cor_hex) + '">Imprimir agora</a>';
			else if (a.impressora_id) h += '<a class="f2-btn pri" href="/farm/impressoras/' + E(a.impressora_id) + '">Trocar bobina</a>';
			if (a.pedido_id) h += '<a class="f2-btn" href="/farm/pedidos/' + E(a.pedido_id) + '">Ver projeto</a>';
			h += "</div></article>";
		});
		h += "</div></section>";
	}
	h += '<section class="f2-sec" id="impressoras"><div class="f2-tit"><h2>Impressoras</h2><a class="f2-btn pq" href="/farm/impressoras">' + ic("mais") + 'Cadastrar ou editar</a></div><div class="f2-grade">';
	(d.imps || []).forEach(function (i) { h += cartaoImp(i, d); });
	h += '<a class="f2-card f2-novo" href="/farm/impressoras">' + ic("mais") + "<b>" + ((d.imps || []).length ? "Adicionar impressora" : "Cadastrar a primeira impressora") + "</b><small>ou conecte a impressora em Dispositivo: ela entra sozinha</small></a></div></section>";
	h += '<section class="f2-sec" id="projetos"><div class="f2-tit"><h2>Projetos em impressão</h2><a class="f2-btn pq" href="/farm/novo">' + ic("mais") + "Novo projeto</a></div>";
	if (!pj.length) h += '<a class="f2-card f2-novo largo" href="/farm/novo">' + ic("mais") + "<b>Nenhum projeto imprimindo</b><small>Envie um arquivo: a Filuna lê, pergunta o que falta e divide entre as impressoras</small></a>";
	pj.forEach(function (p) {
		h += '<article class="f2-card f2-proj"><div class="f2-proj-cab"><div><a href="/farm/pedidos/' + E(p.id) + '"><b class="f2-nome">#' + E(p.numero) + " · " + E(p.nome) + "</b></a><small>" + E(p.arquivo) + " · enviado " + quando(p.criado_em) + '</small></div><div class="f2-acoes">' +
			(p.erros ? '<span class="f2-chip bad">' + p.erros + " erro" + pl(p.erros, "", "s") + "</span>" : "") + (p.ausentes ? '<span class="f2-chip warn">' + p.ausentes + " sem cor</span>" : "") + '<a class="f2-btn" href="/farm/pedidos/' + E(p.id) + '">Abrir</a></div></div>' +
			'<div class="f2-prog-g"><div class="f2-barra g"><i style="width:' + p.pct + '%"></i></div><b>' + p.pct + '%</b></div><div class="f2-nums"><div><small>Decorrido</small><b>' + (p.decorrido_s ? horas(p.decorrido_s) : "não começou") + "</b></div><div><small>Restante</small><b>" + (p.resta_s ? horas(p.resta_s) : "—") +
			"</b></div><div><small>Filamento</small><b>" + g(p.gasto_g) + " <small>de " + g(p.previsto_g) + "</small></b></div><div><small>Peças prontas</small><b>" + p.prontas + " <small>de " + p.total + '</small></b></div></div><div class="f2-pecas">';
		(p.pecas || []).forEach(function (pc) {
			h += '<details class="f2-peca s-' + E(pc.situacao) + '"><summary>' + foto(pc.peca_id, pc.cor) + '<span class="f2-peca-txt"><b>' + E(pc.nome) + " ×" + pc.total + "</b><small>" + cor(pc.cor) + " " + E(pc.material + " " + (pc.cor_nome || "")) + "</small><small>" + pc.prontas + " de " + pc.total + " pronta" + pl(pc.total, "", "s") + "</small></span>" + situacao(pc.situacao) + "</summary>" +
				(pc.situacao == "ausente" ? '<a class="f2-btn pri" href="/farm/pedidos/' + E(p.id) + "?passo=6&grupo=" + grupo(pc.cor) + '">Imprimir agora</a>' : "") + "<ul>";
			(pc.mesas || []).forEach(function (t) {
				h += "<li><span>mesa " + t.numero + "/" + t.total + " · " + E(t.imp_nome || "sem impressora") + "</span>" +
					(t.estado == "imprimindo" ? "<b>" + Math.round(t.progresso || 0) + "% · resta " + horas(t.resta_s || 0) + "</b>" : t.estado == "concluido" ? '<b class="ok">pronta</b>' :
						t.estado == "bloqueado" ? '<b class="warn">' + E((d.bloqueios || {})[t.bloqueio] || "aguardando correção") + "</b>" :
						t.estado == "falhou" ? '<b class="bad">falhou</b> ' + botao("repetir", "Repetir", { trabalho_id: t.id }, "f2-btn pq") : t.estado == "enviado" ? "<b>enviada ao Slicer</b>" : "<b>na fila</b>") + "</li>";
			});
			h += "</ul></details>";
		});
		h += "</div></article>";
	});
	h += "</section>";
	if ((d.pedidos || []).length) {
		h += '<section class="f2-sec"><h2>Esperando suas respostas</h2><div class="f2-grade">';
		d.pedidos.forEach(function (p) { h += '<a class="f2-card f2-linha" href="/farm/pedidos/' + E(p.id) + '"><span class="f2-sq c-azul">' + ic("caixa") + "</span><span><b>#" + E(p.numero) + " · " + E(p.nome) + "</b><small>" + E({ questionario: "Responder as perguntas", calculando: "Medindo tempo e filamento", plano: "Conferir e enviar" }[p.estado] || "") + '</small></span><span class="f2-seta">→</span></a>'; });
		h += "</div></section>";
	}
	h += '<section class="f2-sec" id="filamento"><div class="f2-tit"><h2>Filamento</h2><a class="f2-btn pq" href="/farm/estoque">Ver bobinas</a></div><div class="f2-grade peq">';
	(d.bobinas || []).forEach(function (b) {
		var falta = b.reservado_g > b.restante_g;
		h += '<a class="f2-card f2-bob" href="/farm/estoque">' + carretel(b.cor_hex, (b.restante_g || 0) / (b.peso_inicial_g || 1000) * 100) + "<span><b>" + E(b.material + " " + (b.cor_nome || "")) + "</b><small>nº " + E(b.numero) + " · " + E(b.na_impressora ? "na " + b.na_impressora : "guardada") + (b.nova ? " · nova" : "") +
			'</small><small class="' + (falta ? "warn" : "") + '">' + g(b.restante_g) + (falta ? " · não dá para a fila" : b.reservado_g ? " · " + g(b.reservado_g) + " na fila" : "") + "</small></span></a>";
	});
	if (!(d.bobinas || []).length) h += '<a class="f2-card f2-novo" href="/farm/estoque">' + ic("mais") + "<b>Cadastrar a primeira bobina</b><small>a baixa é automática ao fim de cada impressão</small></a>";
	h += '</div></section><section class="f2-sec"><h2>Projetos finalizados</h2><div class="f2-grade">';
	(d.finalizados || []).forEach(function (p) { h += '<article class="f2-card f2-fim">' + foto(p.peca_id, p.cor) + "<div><b>#" + E(p.numero) + " · " + E(p.nome) + "</b><small>" + quando(p.atualizado_em) + " · " + p.pecas + " peça" + pl(p.pecas, "", "s") + " · " + (p.tempo_s ? horas(p.tempo_s) : "—") + " · " + (p.gasto_g ? g(p.gasto_g) : "—") + '</small><a class="f2-btn pq" href="/farm/novo?de=' + E(p.id) + '">Imprimir de novo</a></div></article>'; });
	if (!(d.finalizados || []).length) h += '<p class="f2-vazio">Os projetos concluídos aparecem aqui para imprimir de novo com um toque.</p>';
	h += '</div></section><details class="f2-card f2-fila"><summary><b>Fila separada por cor</b><span>' + kpi.mesas + " mesa" + pl(kpi.mesas, "", "s") + " · " + kpi.pecas + " peça" + pl(kpi.pecas, "", "s") + " · prazo " + (kpi.prazo_s ? horas(kpi.prazo_s) : "—") +
		'</span></summary><div class="fm-rola"><table class="tab"><tr><th>Cor e material</th><th>Peça · projeto</th><th>Peças</th><th>Mesas</th><th>Impressora</th><th>Filamento</th><th>Tempo</th></tr>';
	(d.fila || []).forEach(function (q) {
		h += '<tr><td><span class="fm-cornome">' + cor(q.cor_hex) + "<b>" + E(q.material + " " + (q.cor_nome || "")) + '</b></span></td><td><a class="fm-peca" href="/farm/pedidos/' + E(q.pedido_id) + '">' + foto(q.peca_id, q.cor_hex, true) + "<span>" + E(q.descricao) + "<small>Projeto #" + E(q.pedido_numero) + " · " + E(q.arquivo) + "</small></span></a></td><td>" + q.pecas + "</td><td>" + q.mesas + "</td><td>" + E(q.impressoras || "—") +
			"</td><td>" + (q.bloqueadas ? '<span class="f2-chip warn">' + E((d.bloqueios || {})[q.bloqueio] || "Aguardando") + "</span>" : q.gramas ? g(q.gramas) : "a medir") + "</td><td><b>" + (q.tempo_s ? horas(q.tempo_s) : "a medir") + "</b></td></tr>";
	});
	if (!(d.fila || []).length) h += '<tr><td colspan="7" class="vazio">Fila vazia.</td></tr>';
	return h + "</table></div></details></div>";
}

function campo(rotulo, dentro) { return '<label class="f2-campo"><span>' + rotulo + "</span>" + dentro + "</label>"; }

function vImpressoras(d) {
	var h = '<div class="f2"><header class="f2-topo"><div><h1>Impressoras</h1><p>' + d.imps.length + " de " + d.lim.farm_impressoras + " no plano " + E(d.lim.plano) + '. O Filuna Slicer atualiza estado e cores sozinho.</p></div><a class="f2-btn" href="/farm">← Farm</a></header>';
	if (!d.lim.farm_impressoras) return h + T.sem_plano(d.lim) + "</div>";
	h += erro(d.erro) + '<section class="f2-sec"><div class="f2-grade">';
	d.imps.forEach(function (i) { h += cartaoImp(i, d); });
	h += '</div></section><section class="f2-sec" id="cadastrar"><h2>Cadastrar impressora</h2><form method="post" class="f2-card f2-form"><input type="hidden" name="acao" value="adicionar">' +
		campo("Nome (como você chama)", '<input name="nome" maxlength="40" placeholder="Ex.: A1-02" required>') +
		campo("Modelo", '<select name="modelo"><option value="">Outra (informar a mesa)</option>' + (d.catalogo || []).map(function (c) { return '<option value="' + E(c.id) + '">' + E(c.nome) + " · mesa " + cm(c.mesa.w) + " × " + cm(c.mesa.d) + " cm</option>"; }).join("") + "</select>") +
		'<div class="fm-outra f2-form-in">' + campo("Nome do modelo", '<input name="modelo_nome" maxlength="60">') + campo("Largura da mesa (cm)", '<input name="mesa_w" inputmode="decimal" placeholder="25,6">') +
		campo("Profundidade (cm)", '<input name="mesa_d" inputmode="decimal" placeholder="25,6">') + campo("Altura (cm)", '<input name="mesa_h" inputmode="decimal" placeholder="25,6">') + "</div>" +
		campo("Cores", '<select name="multicor">' + Object.keys(d.multicor || {}).map(function (k) { return '<option value="' + E(k) + '">' + E(d.multicor[k]) + "</option>"; }).join("") + "</select>") +
		campo("Quantas cores ao mesmo tempo", '<input type="number" name="cores" min="2" max="16" value="4">') +
		'<div class="f2-form-fim"><button class="f2-btn pri grande">' + ic("mais") + "Cadastrar</button><small>Depois, abra a impressora e escolha qual bobina do estoque está nela.</small></div></form></section></div>";
	return h;
}

function vImpressora(d) {
	var imp = d.imp, t = imp.trabalho, c = { imprimindo: "mag", limpar_mesa: "viol", pausada: "warn", offline: "" }[imp.estado]; if (c === undefined) c = "ok";
	var h = '<div class="f2"><header class="f2-topo"><div><h1>' + E(imp.nome) + ' <span class="f2-chip ' + c + '">' + E((d.estados || {})[imp.estado] || imp.estado) + "</span></h1><p>" + E(imp.modelo_nome || "Impressora") + " · mesa " + cm(imp.mesa_w) + " × " + cm(imp.mesa_d) + " × " + cm(imp.mesa_h) + " cm · " + E((d.multicor || {})[imp.multicor] || "") +
		(imp.visto_em ? " · vista pelo Slicer em " + quando(imp.visto_em) : "") + '</p></div><a class="f2-btn" href="/farm">← Farm</a></header><div class="f2-duas"><div class="f2-col">' +
		'<section class="f2-card f2-cam">' + (imp.capa ? '<img class="capa" src="' + E(SITE + imp.capa) + '" alt="' + E(imp.modelo_nome || "Impressora") + '" onerror="this.remove()">' : '<div class="f2-imp-sem">' + ic("imp") + "</div>") + "<small>" + ic("camera") + "A câmera ao vivo fica em Dispositivo, com a impressora conectada.</small></section>" +
		'<section class="f2-card f2-bloco"><h2>Imprimindo agora</h2>';
	if (t && ["imprimindo", "pausada", "limpar_mesa"].indexOf(imp.estado) >= 0) {
		h += '<div class="f2-job g">' + foto(t.peca_id, t.cor_hex) + "<div><b>" + E(t.descricao) + "</b><small>mesa " + t.numero + " de " + t.total + " · " + t.quantidade + " peça" + pl(t.quantidade, "", "s") + ' · <a href="/farm/pedidos/' + E(t.pedido_id) + '">projeto #' + E(t.pedido_numero) + "</a> · " + E(t.arquivo) + "</small><small>" +
			cor(t.cor_hex) + " " + E(t.material + " " + (t.cor_nome || "")) + " · " + (t.gramas ? g(t.gramas) : "filamento a medir") + " · " + (t.tempo_s ? horas(t.tempo_s) : "tempo a medir") + "</small></div></div>";
		if (imp.estado != "limpar_mesa") h += '<div class="f2-prog-g"><div class="f2-barra g"><i style="width:' + Math.round(t.progresso || 0) + '%"></i></div><b>' + Math.round(t.progresso || 0) + "%</b></div><small>resta " + horas(t.resta_s || 0) + "</small>";
	} else h += '<p class="f2-vazio">Nenhuma impressão em andamento.</p>';
	if (imp.estado == "limpar_mesa") h += '<div class="f2-faixa viol"><div><b>' + (t && t.estado == "falhou" ? "Impressão falhou" : "Impressão concluída") + ": limpe a mesa</b><small>A próxima mesa só é enviada depois que você confirmar.</small></div>" + botao("mesa_limpa", "Mesa limpa, enviar a próxima", { impressora_id: imp.id }, "f2-btn pri grande") + "</div>";
	if ((imp.estado == "imprimindo" || imp.estado == "pausada") && t) {
		h += '<div class="f2-ctrl">' + (imp.estado == "imprimindo" ? botao("pausar", "Pausar", {}, "f2-btn pri") : botao("retomar", "Retomar", {}, "f2-btn pri")) + botao("cancelar", "Cancelar impressão", {}, "f2-btn perigo") +
			botao("concluir", "Terminou bem", { trabalho_id: t.id }, "f2-btn") + botao("falhou", "Deu errado", { trabalho_id: t.id }, "f2-btn") + "</div>";
		if (d.comando) h += "<small>Último comando: " + E(d.comando.comando) + " — " + E({ pendente: "esperando o Filuna Slicer buscar", entregue: "entregue ao Filuna Slicer", feito: "feito", falhou: "não foi possível" }[d.comando.estado] || "") + " (" + quando(d.comando.atualizado_em) + ").</small>";
	}
	h += '</section><section class="f2-sec"><h2>Fila desta impressora</h2>';
	(d.fila || []).forEach(function (f, k) {
		h += '<article class="f2-card f2-linha">' + foto(f.peca_id, f.cor_hex) + "<span><b>" + E(f.descricao) + '</b><small><a href="/farm/pedidos/' + E(f.pedido_id) + '">Projeto #' + E(f.pedido_numero) + "</a> · mesa " + f.numero + " de " + f.total + " · " + f.quantidade + " peça" + pl(f.quantidade, "", "s") + "</small><small>" +
			(f.gramas ? g(f.gramas) : "filamento a medir") + " · " + (f.tempo_s ? horas(f.tempo_s) : "tempo a medir") + '</small></span><span class="f2-acoes">' + chipTrab(f, d.bloqueios) +
			((f.estado == "aguardando" || f.estado == "enviado") && imp.estado == "livre" && k == 0 ? botao("iniciar", "Comecei a imprimir", { trabalho_id: f.id }, "f2-btn pri") : f.estado == "falhou" ? botao("repetir", "Repetir", { trabalho_id: f.id }, "f2-btn pri") : "") + "</span></article>";
	});
	if (!(d.fila || []).length) h += '<p class="f2-vazio">Nenhuma mesa esperando nesta impressora.</p>';
	h += '</section></div><aside class="f2-col"><section class="f2-sec"><h2>Bobinas na impressora</h2>';
	(imp.slots || []).forEach(function (s) {
		h += '<form method="post" class="f2-card f2-slotf"><input type="hidden" name="acao" value="carregar"><input type="hidden" name="impressora_id" value="' + E(imp.id) + '"><input type="hidden" name="posicao" value="' + s.posicao + '"><div class="f2-bob">' + carretel(s.cor_hex, s.bobina_id ? (s.restante_g || 0) / 10 : s.material ? 100 : 0) +
			"<span><b>Posição " + s.posicao + ": " + E(s.material ? s.material + " " + (s.cor_nome || "") : "vazia") + "</b><small>" + (s.bobina_id ? "bobina nº " + E(s.bobina_numero) + " · restam " + g(s.restante_g) : s.material ? "informada pelo Slicer; ligue a uma bobina do estoque" : "escolha a bobina") + '</small></span></div><label class="f2-campo"><select name="bobina_id" aria-label="Bobina da posição ' + s.posicao + '"><option value="">Sem bobina</option>' +
			(d.bobinas || []).map(function (b) { return '<option value="' + E(b.id) + '"' + (b.id == s.bobina_id ? " selected" : "") + ">" + E(b.material + " " + (b.cor_nome || "") + " nº " + b.numero + " · " + g(b.restante_g) + (b.na_impressora && b.id != s.bobina_id ? " · na " + b.na_impressora : "")) + "</option>"; }).join("") +
			'</select></label><button class="f2-btn">Salvar bobina</button></form>';
	});
	h += '<small>Trocar a bobina aqui libera na hora as mesas que esperavam essa cor.</small><a class="f2-btn" href="/farm/estoque">' + ic("bobina") + "Cadastrar bobina</a></section>" +
		(["livre", "offline", "limpar_mesa"].indexOf(imp.estado) >= 0 ? botao("remover", "Remover esta impressora da Farm", {}, "f2-btn perigo largo") : "") + "</aside></div></div>";
	return h;
}

function vEstoque(d) {
	var bobs = d.bobinas || [], h = '<div class="f2"><header class="f2-topo"><div><h1>Filamento</h1><p>Cada bobina tem seu número, mesmo quando são iguais. A baixa acontece sozinha ao fim de cada impressão.</p></div><div class="f2-acoes"><a class="f2-btn" href="/farm">← Farm</a><a class="f2-btn pri grande" href="#cadastrar">' + ic("mais") + "Nova bobina</a></div></header>" + erro(d.erro) +
		'<section class="f2-sec"><h2>Suas bobinas</h2><div class="f2-grade">';
	bobs.forEach(function (b) {
		var falta = b.reservado_g > b.restante_g;
		h += '<article class="f2-card f2-bobg' + (falta ? " falta" : "") + '"><div class="f2-bobg-cab">' + carretel(b.cor_hex, (b.restante_g || 0) / (b.peso_inicial_g || 1000) * 100, true) + '<div><b class="f2-nome">' + E(b.material + " " + (b.cor_nome || "")) + "</b><small>nº " + E(b.numero) + (b.marca ? " · " + E(b.marca) : "") + " · " + (b.nova ? "nova, fechada" : "já usada") +
			'</small><span class="f2-chip ' + (b.na_impressora ? "mag" : "") + '">' + E(b.na_impressora ? "Na " + b.na_impressora : "Guardada") + '</span></div></div><div class="f2-nums"><div><small>Restam</small><b>' + g(b.restante_g) + " <small>de " + g(b.peso_inicial_g) + '</small></b></div><div><small>Na fila</small><b class="' + (falta ? "warn" : "") + '">' + g(b.reservado_g) + (falta ? ' <small class="warn">não dá</small>' : "") + "</b></div></div>" +
			(b.preco_kg ? "<small>" + T.brl(b.preco_kg) + " por kg</small>" : "") + '<details class="f2-mais"><summary class="f2-btn">' + ic("lapis") + 'Ajustar</summary><form method="post" class="f2-ajuste"><input type="hidden" name="bobina_id" value="' + E(b.id) + '">' + campo("Gramas que restam", '<input name="restante" inputmode="decimal" value="' + Math.round(b.restante_g || 0) + '">') +
			'<button class="f2-btn pri" name="acao" value="ajustar">Salvar</button><button class="f2-btn perigo" name="acao" value="retirar">Acabou</button></form></details></article>';
	});
	h += '<a class="f2-card f2-novo" href="#cadastrar">' + ic("mais") + "<b>" + (bobs.length ? "Nova bobina" : "Cadastrar a primeira bobina") + '</b><small>toque para preencher abaixo</small></a></div></section><section class="f2-sec" id="cadastrar"><h2>Cadastrar bobina</h2><form method="post" class="f2-card f2-form"><input type="hidden" name="acao" value="adicionar">' +
		campo("Material", '<select name="material">' + (d.materiais || (window.FarmWizard || {}).MATERIAIS || []).map(function (m) { return "<option>" + E(m) + "</option>"; }).join("") + "</select>") + campo("Cor", '<input type="color" name="cor_hex" value="#1E1E1E">') +
		campo("Nome da cor (opcional)", '<input name="cor_nome" maxlength="30" placeholder="Ex.: Preto fosco">') + campo("Marca (opcional)", '<input name="marca" maxlength="40">') + campo("Peso da bobina cheia (g)", '<input name="peso" inputmode="decimal" value="1000">') +
		campo("Preço por kg (" + (window.Filuna && Filuna.simbolo ? Filuna.simbolo() : "R$") + ", opcional)", '<input name="preco_kg" inputmode="decimal" placeholder="' + (window.Filuna && Filuna.moeda && Filuna.moeda() == "USD" ? "25.00" : "120") + '">') +
		campo("Quantas bobinas iguais", '<input type="number" name="quantidade" min="1" max="50" value="1">') + campo("Já usada? Gramas que restam", '<input name="restante" inputmode="decimal" placeholder="Deixe vazio se for nova">') +
		'<label class="f2-marca"><input type="checkbox" name="usada" value="1"><span>A bobina já foi usada (vale o restante informado)</span></label><div class="f2-form-fim"><button class="f2-btn pri grande">' + ic("mais") + "Cadastrar</button></div></form></section>" +
		'<details class="f2-card f2-fila"><summary><b>Histórico de baixas</b><span>' + (d.movimentos || []).length + " lançamento" + pl((d.movimentos || []).length, "", "s") + '</span></summary><div class="fm-rola"><table class="tab"><tr><th>Quando</th><th>Bobina</th><th>Motivo</th><th>Filamento</th><th>Purga</th></tr>';
	(d.movimentos || []).forEach(function (mv) { h += "<tr><td>" + quando(mv.em) + "</td><td>" + E(mv.material + " " + (mv.cor_nome || "") + " · nº " + mv.numero) + "</td><td>" + E(mv.descricao ? mv.descricao + " · " + mv.arquivo : "Ajuste manual") + "</td><td>" + g(mv.gramas) + "</td><td>" + g(mv.purga_g) + "</td></tr>"; });
	if (!(d.movimentos || []).length) h += '<tr><td colspan="5" class="vazio">Nenhuma baixa ainda.</td></tr>';
	return h + "</table></div></details></div>";
}

T.vPainel = vPainel; T.vImpressoras = vImpressoras; T.vImpressora = vImpressora; T.vEstoque = vEstoque;
})();
