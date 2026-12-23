/* Filuna Farm no Slicer — telas iguais às do site (templates farm/*.html do branch site-v2/farm-wizard, portados), rodando aqui.
 * Projeto feito no Slicer: tudo local (arquivo aberto e analisado com o farm_arquivos.py do site no Python do programa,
 * medido fatiando com os perfis da impressora, plano com o farm_plano portado e conferido) e só no fim salvo no site
 * para acompanhar pelo site e pelo app. Pedido feito no site/app: o site planeja; aqui se vê e se age sobre os dados. */
(function () {
"use strict";
var FP = window.FarmPlano, W = window.FarmWizard, E = function (t) { return Filuna.esc(t == null ? "" : String(t)); };
var tela = document.getElementById("tela");
var st = { rota: "/farm", dados: null, local: null, fotos: {}, recarga: 0 };

// ---------------- filtros do site ----------------
var horas = function (s) { return FP.duracao(s); }, g = function (x) { return FP.gramas(x || 0); }, brl = function (v) { return FP.reais(v || 0); };
var cm = function (mm) { return FP.cm(mm); };
function quando(s) { return s && s.length >= 16 ? s.slice(8, 10) + "/" + s.slice(5, 7) + " " + s.slice(11, 16) : ""; }
function pl_(n, um, varios) { return n == 1 ? um : varios; }
function ou(lista) { return lista.length < 2 ? (lista[0] || "") : lista.slice(0, -1).join(", ") + " ou " + lista[lista.length - 1]; }
function unicos(l) { var s = []; l.forEach(function (x) { if (s.indexOf(x) < 0) s.push(x); }); return s; }

// ---------------- macros (farm/_m.html e _w.html) ----------------
function cor(hex, nome) { return '<span class="fm-cor" style="background:' + E(hex || "#EFE9DF") + '"' + (nome ? ' title="' + E(nome) + '"' : "") + "></span>"; }
function foto(pid, hex, gr) {
	var src = pid && st.fotos[pid];
	return '<span class="fm-foto' + (gr ? " g" : "") + '">' + (pid ? '<img data-foto="' + E(pid) + '"' + (src ? ' src="' + src + '"' : "") + ' alt="Foto da peça">'
		: '<span class="fm-foto-vazia" style="background:' + E(hex || "#D9D1C5") + '"></span>') + "</span>";
}
function botao(acao, rotulo, campos, classe, volta) {
	var h = '<form method="post" class="fm-inline"><input type="hidden" name="acao" value="' + E(acao) + '">' + (volta ? '<input type="hidden" name="volta" value="' + E(volta) + '">' : "");
	for (var k in (campos || {})) h += '<input type="hidden" name="' + E(k) + '" value="' + E(campos[k]) + '">';
	return h + '<button data-ajuda="farm.acao" class="' + E(classe || "btn btn-line btn-sm") + '">' + E(rotulo) + "</button></form>";
}
function estado_imp(i, estados) {
	var c = { imprimindo: "mag", limpar_mesa: "viol", pausada: "warn", offline: "" }[i.estado]; if (c === undefined) c = "ok";
	return '<span class="pilula ' + c + '">' + E((estados || {})[i.estado] || i.estado) + "</span>";
}
function estado_trab(t, bloq) {
	if (t.estado == "bloqueado") return '<span class="pilula warn">' + E((bloq || {})[t.bloqueio] || "Aguardando correção") + "</span>";
	if (t.estado == "imprimindo") return '<span class="pilula mag">Imprimindo ' + Math.round(t.progresso || 0) + "%</span>";
	return { concluido: '<span class="pilula ok">Concluída</span>', falhou: '<span class="pilula warn">Falhou</span>', cancelado: '<span class="pilula">Cancelada</span>',
		enviado: '<span class="pilula mag">Enviada ao Slicer</span>' }[t.estado] || '<span class="pilula">Na fila</span>';
}
function acao_correcao(a, volta) {
	if (!a) return "";
	if (a.tipo == "link") return '<a data-ajuda="farm.corrigir" class="btn btn-ink btn-sm" href="' + E(a.href) + '">' + E(a.rotulo) + "</a>";
	if (a.tipo == "carregar") return botao("carregar", a.rotulo, { impressora_id: a.impressora_id, posicao: a.posicao, bobina_id: a.bobina_id }, "btn btn-ink btn-sm", volta);
	return "";
}
function sem_plano(lim) {
	return '<section class="bloco"><h2>A Filuna Farm faz parte dos planos Maker e Negócio</h2><p class="fm-sub">Seu plano atual é ' + E(lim.plano) +
		'. No Maker você organiza até 3 impressoras; no Negócio, até 50.</p><p style="margin-top:16px"><a data-ajuda="farm.ver_planos" class="btn btn-mag btn-sm" href="/conta/plano">Ver planos</a></p></section>';
}
function etapas(passos, passo, alcancado, pid, enviado) {
	var h = '<nav class="fw-etapas" aria-label="Etapas do pedido">';
	passos.forEach(function (t, i) {
		var n = i + 1, feito = n < passo || (enviado && n < 6), pode = pid && n >= 2 && n <= alcancado && !(enviado && n < 6) && n != passo;
		var dentro = '<span class="fw-n">' + (feito ? "✓" : n) + "</span><span><b>" + E(t[0]) + "</b><small>" + E(t[1]) + "</small></span>";
		h += pode ? '<a data-ajuda="farm.etapa" class="fw-etapa' + (feito ? " feito" : "") + '" href="/farm/pedidos/' + E(pid) + "?passo=" + n + '">' + dentro + "</a>"
			: '<span class="fw-etapa' + (feito ? " feito" : "") + (n == passo ? " atual" : "") + (n > alcancado && n != passo ? " bloq" : "") + '">' + dentro + "</span>";
	});
	return h + "</nav>";
}
function linha(lt, agora) {
	var h = '<div class="fw-gantt"><div class="fw-g-in"><div class="fw-g-eixo"><span>Impressora</span><div class="fw-g-marcas">';
	lt.marcas.forEach(function (mk) { h += '<span style="left:' + mk.esq + '%">' + E(mk.rotulo) + "</span>"; });
	h += '</div><span class="fw-g-fim">fim</span></div>';
	lt.lanes.forEach(function (l) {
		h += '<div class="fw-g-lin"><div class="fw-g-nome"><b>' + E(l.nome) + "</b><small>" + E(l.modelo) + '</small></div><div class="fw-g-trilha">';
		l.blocos.forEach(function (b) {
			if (b.tipo == "mesa") h += '<div class="fw-g-b' + (b.tinta != "#fff" ? " claro" : "") + '" style="left:' + b.esq + "%;width:" + b.larg + "%;--c:" + E(b.cor || "#D9D1C5") + '" title="' + E(b.rotulo + " · " + b.tempo) + '"><span>' + E(b.rotulo + " · " + b.tempo) + "</span></div>";
			else if (b.tipo == "limpar") h += '<div class="fw-g-b limpar" style="left:' + b.esq + "%;width:" + b.larg + '%" title="Limpar a mesa e confirmar"></div>';
			else h += '<div class="fw-g-b outro" style="left:' + b.esq + "%;width:" + b.larg + '%" title="Terminando outro pedido"><span>outro pedido</span></div>';
		});
		h += (agora ? '<i class="fw-g-agora"></i>' : "") + '</div><div class="fw-g-fim">' + horas(l.t) + "</div></div>";
	});
	return h + '</div></div><div class="fw-legenda"><span><i style="background:#8E8E8E"></i>mesa, na cor da peça</span><span><i class="limpar"></i>limpar a mesa (espera sua confirmação)</span><span><i class="outro"></i>impressora terminando outro pedido</span></div>';
}
var ICO = { erro: '<svg viewBox="0 0 24 24"><path d="M12 3 2 20h20L12 3Z" fill="currentColor"/><path d="M12 9v5M12 17.2v.3" stroke="#fff" stroke-width="2.2" stroke-linecap="round"/></svg>',
	filamento: '<svg viewBox="0 0 24 24"><circle cx="12" cy="12" r="9" fill="none" stroke="currentColor" stroke-width="2.2"/><circle cx="12" cy="12" r="3.2" fill="currentColor"/><path d="M12 3v3M21 12h-3" stroke="currentColor" stroke-width="2.2" stroke-linecap="round"/></svg>',
	ausente: '<svg viewBox="0 0 24 24"><rect x="3.5" y="3.5" width="17" height="17" rx="4" fill="none" stroke="currentColor" stroke-width="2.2" stroke-dasharray="3.5 2.5"/><path d="M9.6 9.4a2.5 2.5 0 1 1 3.4 2.3c-.7.3-1 .8-1 1.5v.4M12 16.6v.2" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"/></svg>',
	limpar: '<svg viewBox="0 0 24 24"><rect x="3" y="14" width="18" height="5" rx="1.5" fill="currentColor"/><path d="m8 9 3 3 6-7" fill="none" stroke="currentColor" stroke-width="2.4" stroke-linecap="round" stroke-linejoin="round"/></svg>',
	atencao: '<svg viewBox="0 0 24 24"><circle cx="12" cy="12" r="10" fill="currentColor"/><path d="M12 7v6M12 16.5v.3" stroke="#fff" stroke-width="2.2" stroke-linecap="round"/></svg>' };
function icone(tipo) { var t = { falhou: "erro", filamento: "filamento", estoque_baixo: "filamento", falta_cor: "ausente", limpar: "limpar" }[tipo] || "atencao"; return '<span class="fd-ico ' + t + '" aria-hidden="true">' + ICO[t] + "</span>"; }
function situacao(s) { return { pronta: '<span class="pilula ok">Pronta</span>', imprimindo: '<span class="pilula mag">Imprimindo</span>', ausente: '<span class="pilula warn">Peça ausente</span>', falhou: '<span class="pilula fd-erro">Erro</span>', fila: '<span class="pilula">Na fila</span>' }[s] || ""; }
function pq(exp, k) { return exp && exp[k] ? '<div class="fm-pq"><p><b>Por quê:</b> ' + E(exp[k][0]) + '</p><p class="res"><b>Resultado:</b> ' + E(exp[k][1]) + "</p></div>" : ""; }

// ---------------- telas do site ----------------
// ---- Farm fácil (2.5.109): o mesmo painel do site (farm2/painel.html + _c.html cartao), com os dados de d.farm ----
function cartaoFF(c) {
	// 2.5.110: igual ao desenho aprovado (13-farm-computador): câmera ou foto da peça em cima, peça e tempo, botões de ação
	var t = c.trabalho, vv = c.vivo, cl = { imprimindo: "imp", limpar_mesa: "pro", pausada: "err", offline: "off" }[c.estado] || (c.motivo ? "par" : "liv");
	var ativo = ["imprimindo", "pausada", "limpar_mesa"].indexOf(c.estado) >= 0;
	var pct = c.estado == "limpar_mesa" ? 100 : Math.round(+((t || vv || {}).progresso) || 0);
	var img = c.camera && ativo ? '<img data-cam="' + E(c.id) + '" alt="Câmera de ' + E(c.nome) + '">'
		: t && t.peca_id && ativo ? '<img class="peca" data-foto="' + E(t.peca_id) + '"' + (st.fotos[t.peca_id] ? ' src="' + st.fotos[t.peca_id] + '"' : "") + ' alt="Foto da peça">'
		: c.capa ? '<img class="capa" data-capa="' + E(c.capa) + '" alt="">' : "";
	var h = '<article class="ff-cartao' + (c.alerta ? " alerta" : "") + '"><a data-ajuda="farm.abrir_impressora" class="ff-cam" href="/farm/impressoras/' + E(c.id) + '">' + img +
		'<span class="ff-st ' + (c.alerta ? "err" : cl) + '">' + E(c.alerta && c.estado == "pausada" ? "Pausada pela vigia" : c.estado_nome) + '</span><span class="ff-nome">' + E((c.modelo && c.modelo != c.nome ? c.modelo + " · " : "") + c.nome) + "</span>" +
		(ativo ? '<span class="ff-prog' + (c.estado == "limpar_mesa" ? " cheio" : "") + '"><i style="width:' + pct + '%"></i></span><span class="ff-pct">' + pct + "%</span>" : "") + '</a><div class="ff-info">';
	if (c.alerta) h += '<p class="ff-aviso-ia"><b>' + E(c.alerta.texto) + "</b> Olhe a câmera antes de continuar.</p>";
	if (c.motivo && !c.alerta) h += '<p class="ff-motivo">' + E(c.motivo) + "</p>";
	if (t) {
		h += '<div class="ff-peca"><b>' + E(t.peca) + "</b><span>Pedido nº " + E(t.pedido) + (t.pedido_nome ? " · " + E(t.pedido_nome) : "") + " · " + t.mesa + " de " + t.mesas + "</span></div>";
		if (c.estado == "imprimindo") h += '<div class="ff-linha"><span class="ff-tempo">' + horas(t.resta_s || 0) + "</span>" + (t.termina ? '<span class="ff-fim' + (t.passa_do_horario ? " tarde" : "") + '">termina ' + E(t.termina) + (t.passa_do_horario ? ", depois de fechar" : "") + "</span>" : "") + "</div>";
		else if (c.estado == "limpar_mesa") h += '<div class="ff-linha"><span class="ff-tempo">' + (t.terminou ? "Terminou às " + E(t.terminou) : "Terminou") + "</span></div>";
	} else if (vv) {
		h += '<div class="ff-peca"><b>' + E(vv.peca) + "</b><span>Fora da fila da Farm · ao vivo pelo Filuna Slicer</span></div>";
		if (vv.resta) h += '<div class="ff-linha"><span class="ff-tempo">' + E(vv.resta) + "</span><span class=\"ff-fim\">restante</span></div>";
	} else if (c.estado == "limpar_mesa") h += '<div class="ff-peca"><b>Impressão concluída</b><span>tire a peça e limpe a mesa' + (c.na_fila ? " · " + c.na_fila + " mesa" + pl_(c.na_fila, "", "s") + " na fila" : "") + "</span></div>";
	else h += '<div class="ff-peca"><b>' + (c.estado == "offline" ? "Desligada" : "Livre") + "</b><span>" + (c.na_fila ? c.na_fila + " mesa" + pl_(c.na_fila, "", "s") + " na fila" : c.estado == "offline" ? "o Filuna Slicer não vê esta impressora agora" : "pronta para a próxima mesa") + "</span></div>";
	h += '<div class="ff-chips">';
	if (t && t.material) h += '<span><i class="ff-dot" style="background:' + E(t.cor || "#ddd") + '"></i>' + E(t.material + " " + (t.cor_nome || "")) + (t.gramas ? " · " + g(t.gramas) : "") + "</span>";
	if (!t) (c.slots || []).slice(0, 4).forEach(function (sl) { h += '<span><i class="ff-dot" style="background:' + E(sl.cor || "#ddd") + '"></i>' + E(sl.material + " " + (sl.cor_nome || "")) + "</span>"; });
	var tp = c.temperaturas || {};
	if (tp.bico || tp.mesa) h += "<span>" + (tp.bico ? "Bico " + tp.bico.atual + "°" : "") + (tp.bico && tp.mesa ? " · " : "") + (tp.mesa ? "Mesa " + tp.mesa.atual + "°" : "") + "</span>";
	h += '</div><div class="ff-bts">';
	var abrir = '<a data-ajuda="farm.abrir_impressora" class="ff-b" href="/farm/impressoras/' + E(c.id) + '">';
	if (c.estado == "limpar_mesa") h += botao("mesa_limpa", "Mesa limpa, mandar a próxima", { impressora_id: c.id }, "ff-b forte");
	else if (c.estado == "imprimindo") {
		if (c.pular) h += '<a data-ajuda="farm.pular_peca" class="ff-b" href="/farm/impressoras/' + E(c.id) + '#mesa">Pular peça</a>';
		h += '<button data-ajuda="farm.pausar" class="ff-b" data-ffcmd="pausar" data-imp="' + E(c.id) + '">Pausar</button>';
		if (c.camera) h += abrir + "Câmera</a>";
	} else if (c.estado == "pausada") {
		h += (c.camera ? '<a data-ajuda="farm.abrir_impressora" class="ff-b forte" href="/farm/impressoras/' + E(c.id) + '">Ver câmera agora</a>' : "") +
			'<button data-ajuda="farm.continuar" class="ff-b' + (c.camera ? "" : " forte") + '" data-ffcmd="retomar" data-imp="' + E(c.id) + '">Continuar</button><button data-ajuda="farm.cancelar_impressao" class="ff-b" data-ffcmd="cancelar" data-imp="' + E(c.id) + '">Cancelar</button>';
	} else h += abrir + "Abrir</a>";
	return h + "</div></div></article>";
}

function painelFF(d) {
	// 2.5.110: sem resposta do site, aviso claro (antes aparecia "undefined impressoras")
	if (!d.farm || !d.farm.resumo) return '<section class="bloco fd-vazio"><b>Não consegui ler a Farm agora.</b><p>O site da Filuna não respondeu. A tela tenta de novo sozinha em alguns segundos; as impressões continuam normalmente.</p></section>';
	var f = d.farm, r = f.resumo, hz = f.horario || {};
	["impressoras", "imprimindo", "parada", "pronta", "alerta", "na_fila", "bobinas_acabando"].forEach(function (k) { r[k] = r[k] || 0; });
	f.cartoes = f.cartoes || [];
	var h = '<nav class="ff-pulso" aria-label="Resumo da farm"><span class="ff-pz on"><b>' + r.impressoras + "</b> impressora" + pl_(r.impressoras, "", "s") + "</span>" +
		'<span class="ff-pz imp"><b>' + r.imprimindo + '</b> imprimindo</span><span class="ff-pz par"><b>' + r.parada + "</b> parada" + pl_(r.parada, "", "s") + "</span>" +
		'<span class="ff-pz pro"><b>' + r.pronta + "</b> pronta" + pl_(r.pronta, "", "s") + ' para retirar</span><span class="ff-pz err"><b>' + r.alerta + '</b> com alerta</span><span class="ff-sep"></span>' +
		'<span class="ff-pz"><b>' + r.na_fila + '</b> na fila</span><span class="ff-pz mat"><b>' + r.bobinas_acabando + "</b> bobina" + pl_(r.bobinas_acabando, "", "s") + " acabando</span></nav>";
	h += '<div class="ff-miolo"><section class="ff-grade">';
	f.cartoes.forEach(function (c) { h += cartaoFF(c); });
	if (!f.cartoes.length) h += '<a data-ajuda="farm.primeira_impressora" class="ff-cartao ff-novo" href="/farm/impressoras"><b>Cadastrar a primeira impressora</b><small>ou conecte no Dispositivo: ela entra sozinha</small></a>';
	h += "</section>";
	h += '<aside class="ff-trilho"><a data-ajuda="farm.novo_projeto" class="ff-soltar" href="/farm/novo"><b>Enviar um 3MF</b><span>A Filuna acha as peças, as cores e o material, coloca na fila e, se você quiser, no catálogo.</span></a><h2>Próximas na fila</h2><ol class="ff-fila">';
	(f.proximas || []).forEach(function (q) { h += "<li>" + foto(q.peca_id, q.cor_hex, true) + "<div><b>" + E(q.descricao) + "</b><span>" + q.quantidade + " un. · " + E(q.impressora || "qualquer impressora") + (q.tempo_s ? " · " + horas(q.tempo_s) : "") + "</span></div></li>"; });
	if (!(f.proximas || []).length) h += '<li class="ff-vazio">A fila está vazia.</li>';
	h += "</ol>";
	if ((f.acabando || []).length) { h += '<div class="ff-acaba"><b>Bobinas acabando</b>'; f.acabando.forEach(function (b) { h += '<div class="ff-bob"><i class="ff-dot" style="background:' + E(b.cor_hex) + '"></i>' + E(b.material + " " + (b.cor_nome || "") + " nº " + b.numero) + "<span>" + g(b.restante_g) + "</span></div>"; }); h += "</div>"; }
	var dias = [["0", "Seg"], ["1", "Ter"], ["2", "Qua"], ["3", "Qui"], ["4", "Sex"], ["5", "Sáb"], ["6", "Dom"]];
	h += '<div class="ff-horario-form" id="ffHorario" hidden><h2>Horário de funcionamento</h2><label class="ff-check"><input type="checkbox" id="ffAtivo"' + (hz.ativo ? " checked" : "") + "> Fora do horário, não começar mesa nova</label>" +
		'<div class="ff-horas"><label>Abre <input type="time" id="ffAbre" value="' + E(hz.abre || "08:00") + '"></label><label>Fecha <input type="time" id="ffFecha" value="' + E(hz.fecha || "22:00") + '"></label></div><div class="ff-dias">' +
		dias.map(function (x) { return '<label><input type="checkbox" class="ffDia" value="' + x[0] + '"' + ((hz.dias || "0123456").indexOf(x[0]) >= 0 ? " checked" : "") + ">" + x[1] + "</label>"; }).join("") +
		'</div><button data-ajuda="farm.salvar_horario" class="ff-b" id="ffSalvarHorario">Salvar horário</button><span class="ff-msg" id="ffMsg"></span></div></aside></div>';
	return h;
}

function vPainel(d) {
	var lim = d.lim, kpi = d.kpi, hz = (d.farm || {}).horario || {};
	var h = '<header class="ff-topo"><div><h1>Farm</h1><p class="ff-horario"><span class="ff-luz' + (hz.aberta === false ? " fechada" : "") + '"></span>' + E(hz.texto || "Sem horário de funcionamento") + " " + (hz.falta ? "<em>" + E(hz.falta) + "</em>" : "") +
		'<a data-ajuda="farm.horario" href="#ffHorario" id="ffAbrirHorario">' + (hz.ativo ? "Mudar horário" : "Definir horário") + "</a></p></div>" +
		(lim.farm_impressoras ? '<div class="ff-topo-bts"><button data-ajuda="farm.ligar_farm" class="btn btn-line" id="ffFarmLigar" hidden></button><a data-ajuda="farm.novo_projeto" class="btn btn-mag" href="/farm/novo">Enviar impressão</a></div>' : "") + "</header>";
	if (!lim.farm_impressoras) return h + sem_plano(lim);
	var pj = d.projetos || [], gasto = 0, previsto = 0, ausentes = 0, resta = 0;
	pj.forEach(function (p) { gasto += p.gasto_g || 0; previsto += p.previsto_g || 0; ausentes += p.ausentes || 0; resta = Math.max(resta, p.resta_s || 0); });
	var av = d.avisos || [], falhou = av.filter(function (a) { return a.tipo == "falhou"; });
	h += painelFF(d);
	if (av.length) {
		h += '<section class="fd-alertas" aria-label="Alertas">';
		av.forEach(function (a) {
			h += '<div class="fd-alerta">' + icone(a.tipo) + '<div class="fd-alerta-txt"><b>' + E(a.titulo) + "</b><p>" + E(a.texto) + '</p><div class="fm-acoes">';
			if (a.tipo == "limpar") h += botao("mesa_limpa", "Mesa limpa, enviar a próxima", { impressora_id: a.impressora_id }, "btn btn-ink btn-sm");
			else if (a.tipo == "falhou") h += botao("repetir", "Repetir esta mesa", { trabalho_id: (a.trabalho || {}).id }, "btn btn-ink btn-sm");
			else if (a.tipo == "falta_cor" && a.pedido_id) h += '<a data-ajuda="farm.imprimir_agora" class="btn btn-ink btn-sm" href="/farm/pedidos/' + E(a.pedido_id) + "?passo=6&grupo=" + E(((a.trabalho || {}).cor_hex || "#000000").replace("#", "").toUpperCase()) + '">Imprimir agora</a>';
			else if (a.impressora_id) h += '<a data-ajuda="farm.trocar_bobina" class="btn btn-ink btn-sm" href="/farm/impressoras/' + E(a.impressora_id) + '">Trocar bobina</a>';
			if (a.pedido_id) h += '<a data-ajuda="farm.ver_pedido" class="btn btn-line btn-sm" href="/farm/pedidos/' + E(a.pedido_id) + '">Ver pedido</a>';
			h += "</div></div></div>";
		});
		h += "</section>";
	}
	h += '<div class="fm-duas"><div class="fm-principal"><div class="fm-tit"><h2>Projetos em impressão</h2><a data-ajuda="farm.novo_projeto" href="/farm/novo">Adicionar projeto</a></div>';
	if (!pj.length) h += '<section class="bloco fd-vazio"><b>Nenhum projeto imprimindo agora.</b><p>Adicione um projeto: o Filuna lê o arquivo, faz as perguntas e divide entre as impressoras.</p><a data-ajuda="farm.novo_projeto" class="btn btn-mag btn-sm" href="/farm/novo">+ Adicionar projeto</a></section>';
	pj.forEach(function (p) {
		h += '<article class="bloco fd-proj"><div class="fd-proj-cab"><div><a data-ajuda="farm.ver_pedido" href="/farm/pedidos/' + E(p.id) + '"><b>#' + E(p.numero) + " · " + E(p.nome) + "</b></a><small>" + E(p.arquivo) + " · enviado " + quando(p.criado_em) + '</small></div><div class="fd-pilulas">' +
			(p.erros ? '<span class="pilula fd-erro">' + icone("falhou") + p.erros + " erro" + pl_(p.erros, "", "s") + "</span>" : "") + (p.ausentes ? '<span class="pilula warn">' + p.ausentes + " ausente" + pl_(p.ausentes, "", "s") + "</span>" : "") +
			'<a data-ajuda="farm.ver_pedido" class="btn btn-line btn-sm" href="/farm/pedidos/' + E(p.id) + '">Abrir</a></div></div><div class="fd-prog"><div class="fm-barra"><i style="width:' + p.pct + '%"></i></div><b>' + p.pct + "%</b></div>" +
			'<div class="fd-nums"><div><span>Decorrido</span><b>' + (p.decorrido_s ? horas(p.decorrido_s) : "ainda não começou") + "</b></div><div><span>Restante</span><b>" + (p.resta_s ? horas(p.resta_s) : "—") + "</b></div>" +
			"<div><span>Material gasto</span><b>" + g(p.gasto_g) + " <small>de " + g(p.previsto_g) + "</small></b></div><div><span>Peças prontas</span><b>" + p.prontas + " <small>de " + p.total + '</small></b></div></div><div class="fd-pecas">';
		(p.pecas || []).forEach(function (pc) {
			h += '<div class="fd-peca s-' + E(pc.situacao) + '">' + foto(pc.peca_id, pc.cor) + '<div class="fd-peca-txt"><div class="fd-peca-cab"><b>' + E(pc.nome) + " ×" + pc.total + "</b>" + situacao(pc.situacao) + "</div><small>" + cor(pc.cor) + " " + E([pc.material, pc.cor_nome].filter(Boolean).join(" ")) + " · " + pc.prontas + " de " + pc.total + " pronta" + pl_(pc.total, "", "s") + "</small>" +
				(pc.situacao == "ausente" ? '<a data-ajuda="farm.imprimir_agora" class="fd-link fd-agora" href="/farm/pedidos/' + E(p.id) + "?passo=6&grupo=" + E((pc.cor || "#000000").replace("#", "").toUpperCase()) + '">Imprimir agora</a>' : "") + "<ul>";
			(pc.mesas || []).forEach(function (t) {
				h += "<li>mesa " + t.numero + "/" + t.total + " · " + E(t.imp_nome || "sem impressora") + " · " +
					(t.estado == "imprimindo" ? "<b>" + Math.round(t.progresso || 0) + "%</b>, resta " + horas(t.resta_s || 0) : t.estado == "concluido" ? "pronta" :
						t.estado == "bloqueado" ? '<b class="fd-warn">' + E((d.bloqueios || {})[t.bloqueio] || "aguardando correção") + "</b>" :
						t.estado == "falhou" ? '<b class="fd-erro-t">falhou</b> ' + botao("repetir", "Repetir", { trabalho_id: t.id }, "fd-link") : t.estado == "enviado" ? "enviada ao Slicer" : "na fila") + "</li>";
			});
			h += "</ul></div></div>";
		});
		h += "</div></article>";
	});
	h += '<details class="bloco fd-fila"><summary data-ajuda="farm.fila_por_cor"><b>Fila separada por cor</b><span>' + kpi.mesas + " mesa" + pl_(kpi.mesas, "", "s") + " · " + kpi.pecas + " peça" + pl_(kpi.pecas, "", "s") + " · prazo " + (kpi.prazo_s ? horas(kpi.prazo_s) : "—") +
		'</span></summary><div class="fm-rola"><table class="tab"><tr><th>Cor e material</th><th>Peça · pedido</th><th>Peças</th><th>Mesas</th><th>Impressora</th><th>Filamento</th><th>Tempo</th></tr>';
	(d.fila || []).forEach(function (q) {
		h += '<tr><td><span class="fm-cornome">' + cor(q.cor_hex) + "<b>" + E(q.material + " " + (q.cor_nome || "")) + '</b></span></td><td><a data-ajuda="farm.ver_pedido" class="fm-peca" href="/farm/pedidos/' + E(q.pedido_id) + '">' + foto(q.peca_id, q.cor_hex, true) + "<span>" + E(q.descricao) + "<small>Pedido #" + E(q.pedido_numero) + " · " + E(q.arquivo) + "</small></span></a></td><td>" + q.pecas + "</td><td>" + q.mesas + "</td><td>" + E(q.impressoras || "—") +
			"</td><td>" + (q.bloqueadas ? '<span class="pilula warn">' + E((d.bloqueios || {})[q.bloqueio] || "Aguardando") + "</span>" : q.gramas ? g(q.gramas) : "a medir") + "</td><td><b>" + (q.tempo_s ? horas(q.tempo_s) : "a medir") + "</b></td></tr>";
	});
	if (!(d.fila || []).length) h += '<tr><td colspan="7" class="vazio">Fila vazia.</td></tr>';
	h += '</table></div></details></div><aside class="fm-lado">';
	if ((d.pedidos || []).length) {
		h += '<section class="bloco"><h2 class="fw-h">Projetos esperando suas respostas</h2>';
		d.pedidos.forEach(function (p) { h += '<a data-ajuda="farm.continuar_pedido" class="fd-linha" href="/farm/pedidos/' + E(p.id) + '"><span><b>#' + E(p.numero) + " · " + E(p.nome) + "</b><small>" + E({ questionario: "responder as perguntas", calculando: "medindo tempo e filamento", plano: "conferir e enviar" }[p.estado] || "") + '</small></span><span class="fd-seta">→</span></a>'; });
		h += "</section>";
	}
	h += '<section class="bloco"><div class="fm-tit"><h2>Projetos finalizados</h2></div>';
	(d.finalizados || []).forEach(function (p) { h += '<div class="fd-fim">' + foto(p.peca_id, p.cor, true) + "<div><b>#" + E(p.numero) + " · " + E(p.nome) + "</b><small>" + quando(p.atualizado_em) + " · " + p.pecas + " peça" + pl_(p.pecas, "", "s") + " · " + (p.tempo_s ? horas(p.tempo_s) : "—") + " · " + (p.gasto_g ? g(p.gasto_g) : "—") + '</small></div><a data-ajuda="farm.imprimir_de_novo" class="btn btn-line btn-sm" href="/farm/novo?de=' + E(p.id) + '">Imprimir de novo</a></div>'; });
	if (!(d.finalizados || []).length) h += '<p class="vazio">Os projetos concluídos aparecem aqui para imprimir de novo.</p>';
	h += '</section><section class="bloco"><div class="fm-tit"><h2>Estoque de filamento</h2><a data-ajuda="farm.ver_estoque" href="/farm/estoque">Ver bobinas</a></div>';
	(d.bobinas || []).forEach(function (b) { h += '<div class="fm-bob">' + cor(b.cor_hex) + "<div><b>" + E(b.material + " " + (b.cor_nome || "") + " · nº " + b.numero) + "</b><small>" + E(b.na_impressora ? "na " + b.na_impressora : "guardada") + (b.nova ? " · nova" : "") + '</small></div><div class="fm-bob-g"><b>' + g(b.restante_g) + "</b>" + (b.reservado_g > b.restante_g ? '<small class="warn">insuficiente</small>' : b.reservado_g ? "<small>" + g(b.reservado_g) + " na fila</small>" : "") + "</div></div>"; });
	if (!(d.bobinas || []).length) h += '<p class="vazio">Nenhuma bobina. <a data-ajuda="farm.ver_estoque" href="/farm/estoque">Cadastre a primeira</a>.</p>';
	return h + '<p class="fm-nota">A baixa é automática: ao fim de cada impressão o sistema desconta da bobina o filamento usado e a purga.</p></section></aside></div>';
}

function vImpressoras(d) {
	var h = '<div class="cab-pag"><div><h1>Impressoras</h1><p>' + d.imps.length + " de " + d.lim.farm_impressoras + " no plano " + E(d.lim.plano) + '. O Filuna Slicer atualiza estado e cores sozinho.</p></div></div>';
	if (!d.lim.farm_impressoras) return h + sem_plano(d.lim);
	if (d.erro) h += '<div class="alerta erro">' + E(d.erro) + "</div>";
	h += '<section class="bloco" style="padding:8px 24px"><table class="tab"><tr><th>Impressora</th><th>Mesa</th><th>Cores carregadas</th><th>Estado</th><th>Fila</th></tr>';
	d.imps.forEach(function (i) {
		h += '<tr><td><a data-ajuda="farm.abrir_impressora" href="/farm/impressoras/' + E(i.id) + '"><b>' + E(i.nome) + '</b></a><small class="fm-bloco">' + E(i.modelo_nome || "") + (i.origem == "slicer" ? " · pelo Slicer" : "") + "</small></td><td>" + cm(i.mesa_w) + " × " + cm(i.mesa_d) + " × " + cm(i.mesa_h) + " cm</td><td>" +
			(i.slots || []).map(function (s) { return '<span class="fm-cornome">' + cor(s.cor_hex) + E(s.material ? s.material + " " + (s.cor_nome || "") : "vazia") + "</span>"; }).join(" ") + "</td><td>" + estado_imp(i, d.estados) + "</td><td>" + i.na_fila + " mesa" + pl_(i.na_fila, "", "s") + "</td></tr>";
	});
	if (!d.imps.length) h += '<tr><td colspan="5" class="vazio">Nenhuma impressora cadastrada.</td></tr>';
	h += '</table></section><section class="bloco"><h2>Cadastrar impressora</h2><form method="post" class="fm-form"><input type="hidden" name="acao" value="adicionar">' +
		'<label class="campo"><span>Nome (como você chama)</span><input name="nome" maxlength="40" placeholder="Ex.: A1-02" required></label><label class="campo"><span>Modelo</span><select name="modelo"><option value="">Outra (informar a mesa)</option>' +
		(d.catalogo || []).map(function (c) { return '<option value="' + E(c.id) + '">' + E(c.nome) + " · mesa " + cm(c.mesa.w) + " × " + cm(c.mesa.d) + " cm</option>"; }).join("") + "</select></label>" +
		'<div class="fm-outra"><label class="campo"><span>Nome do modelo</span><input name="modelo_nome" maxlength="60"></label><label class="campo"><span>Largura da mesa (cm)</span><input name="mesa_w" inputmode="decimal" placeholder="25,6"></label>' +
		'<label class="campo"><span>Profundidade (cm)</span><input name="mesa_d" inputmode="decimal" placeholder="25,6"></label><label class="campo"><span>Altura (cm)</span><input name="mesa_h" inputmode="decimal" placeholder="25,6"></label></div>' +
		'<label class="campo"><span>Cores</span><select name="multicor">' + Object.keys(d.multicor || {}).map(function (k) { return '<option value="' + E(k) + '">' + E(d.multicor[k]) + "</option>"; }).join("") + "</select></label>" +
		'<label class="campo"><span>Quantas cores ao mesmo tempo</span><input type="number" name="cores" min="2" max="16" value="4"></label><div class="fm-form-fim"><button data-ajuda="farm.cadastrar_impressora" class="btn btn-ink">Cadastrar</button></div></form>' +
		'<p class="fm-nota">Depois de cadastrar, abra a impressora e escolha qual bobina do estoque está nela.</p></section>';
	return h;
}

// Pular peça (2.5.110, tela aprovada pelo dono em 16/12): mesa vista de cima + lista com caixa de marcar, confirmação
// "não dá para desfazer" e "pulada" só depois que a impressora confirma (R2, R3, R4). Torre de purga e saia não entram (R5).
var PULAR = window.FilunaPular = window.FilunaPular || { marcadas: {}, enviado: {} }; // enviado[impId|objeto] = hora do pedido (espera a impressora confirmar)
function mesaFF(d) {
	var av = d.ao_vivo || {}, imp = d.imp;
	var ob = (av.objetos || []).filter(function (o) { return !/wipe|tower|purge|skirt|brim|prime/i.test(o.id || ""); });
	if (!ob.length) return "";
	var restam = ob.filter(function (o) { return o.estado != "pulada" && o.estado != "feito"; }).length;
	var W = imp.mesa_w || 256, D = imp.mesa_d || 256, agora = Date.now();
	var marc = PULAR.marcadas[imp.id] || {};
	ob.forEach(function (o) { if (o.estado == "pulada" || o.estado == "feito") delete marc[o.id]; });   // pulada não fica marcada
	var nMarc = Object.keys(marc).length, espera = function (o) { return agora - (PULAR.enviado[imp.id + "|" + o.id] || 0) < 60000 && o.estado != "pulada" && o.estado != "feito"; };
	var sobram = restam - nMarc - ob.filter(function (o) { return espera(o) && !marc[o.id]; }).length, naFila = !!imp.trabalho;
	var h = '<section class="bloco" id="mesa" data-fila="' + (naFila ? 1 : 0) + '"><h2>Pular peça</h2><p class="ff-pular-aviso" id="ffPularAviso" role="status">' +
		(av.pular ? "Toque na peça no desenho ou na lista. O desenho vem do próprio arquivo que está imprimindo." : "Esta impressora ainda não deixa pular peça pelo Filuna.") +
		'</p><div class="fp-grade"><div><div class="ff-mesa"><div class="ff-placa"></div>';
	ob.forEach(function (o, k) {
		if (!o.caixa) return;
		var x0 = 6 + o.caixa[0] / W * 88, y0 = 6 + (D - o.caixa[3]) / D * 88, w = Math.max(5, (o.caixa[2] - o.caixa[0]) / W * 88), hh = Math.max(5, (o.caixa[3] - o.caixa[1]) / D * 88);
		var ultima = sobram <= 1 && !marc[o.id] && o.estado != "pulada", bloq = o.estado == "feito" || o.estado == "pulada" || !av.pular || ultima || espera(o);
		h += '<button data-ajuda="farm.marcar_peca" class="ff-obj ' + E(o.estado) + (marc[o.id] ? " marcada" : "") + '" data-pmarca="' + E(o.id) + '" data-imp="' + E(imp.id) + '" style="left:' + x0.toFixed(1) + "%;top:" + y0.toFixed(1) + "%;width:" + w.toFixed(1) + "%;height:" + hh.toFixed(1) + '%"' +
			(bloq ? " disabled" : "") + ' title="' + E(o.nome) + '">' + (k + 1) + (w >= 14 ? "<small>" + E((o.nome || "").slice(0, 14)) + "</small>" : "") + "</button>";   // peça pequena: só o número (o nome está na lista)
	});
	h += '</div><div class="ff-leg"><span><i style="background:#6EA0F0"></i>Imprimindo</span><span><i style="background:#FF2E8A"></i>Marcada para pular</span><span><i style="background:#9aa0a6"></i>Já pulada</span><span>Torre, saia e aba não entram</span></div></div><div class="fp-lista">';
	ob.forEach(function (o, k) {
		var chave = imp.id + "|" + o.id, pedido = PULAR.enviado[chave], ultima = sobram <= 1 && !marc[o.id] && o.estado != "pulada";
		var sub = o.estado == "pulada" ? "A impressora confirmou" : pedido && agora - pedido < 60000 ? "Conferindo com a impressora…" :
			pedido ? "A impressora não confirmou" : ultima ? "Última peça: não dá para pular (use Cancelar impressão)" : o.estado == "agora" ? "Imprimindo agora" : "Na vez";
		var tag = o.estado == "pulada" ? '<span class="fp-tag c">Pulada ✓</span>' : pedido && agora - pedido < 60000 ? '<span class="fp-tag a">Aguarde</span>' : marc[o.id] ? '<span class="fp-tag p">Marcada</span>' : "";
		var bloq = o.estado == "feito" || o.estado == "pulada" || !av.pular || ultima || (pedido && agora - pedido < 60000);
		h += '<label data-ajuda="farm.marcar_peca" class="fp-item' + (marc[o.id] ? " on" : "") + (bloq ? " off" : "") + '"><input type="checkbox" data-pmarca="' + E(o.id) + '" data-imp="' + E(imp.id) + '"' + (marc[o.id] ? " checked" : "") + (bloq ? " disabled" : "") +
			'><span class="n">' + (k + 1) + '</span><span class="nm">' + E(o.nome) + "<small>" + E(sub) + "</small></span>" + tag + "</label>";
		if (pedido && agora - pedido >= 60000 && o.estado != "pulada")
			h += '<div class="fp-falha"><b>A impressora não confirmou</b> Mandamos o pedido, mas a impressora não disse que pulou a peça ' + (k + 1) + '. Olhe a câmera: se o bico ainda passa na peça, tente de novo ou pause. <button data-ajuda="farm.pular_tentar_de_novo" class="btn peq" data-pnovo="' + E(o.id) + '" data-imp="' + E(imp.id) + '">Tentar de novo</button></div>';
	});
	h += '<p class="fp-nota">A impressora para de fazer só a peça marcada e continua as outras. ' + (naFila ? "A peça pulada volta para a fila do pedido. " : "") + 'Se sobrar uma peça só, ela não pode ser pulada: aí é "Cancelar impressão".</p>' +
		(av.pular ? '<button data-ajuda="farm.pular_pecas" class="btn btn-ink" id="fpPular" data-imp="' + E(imp.id) + '"' + (nMarc ? "" : " disabled") + ">Pular " + (nMarc || "") + " peça" + (nMarc > 1 ? "s" : "") + "</button>" : "") + "</div></div>";
	return h + '<div class="fp-vela" id="fpConf" hidden></div></section>';
}

function vImpressora(d) {
	var imp = d.imp, t = imp.trabalho, h = '<div class="cab-pag"><div><h1>' + E(imp.nome) + " " + estado_imp(imp, d.estados) + "</h1><p>" + E(imp.modelo_nome || "Impressora") + " · mesa " + cm(imp.mesa_w) + " × " + cm(imp.mesa_d) + " × " + cm(imp.mesa_h) + " cm · " + E((d.multicor || {})[imp.multicor] || "") +
		(imp.visto_em ? " · vista pelo Slicer em " + quando(imp.visto_em) : "") + '</p></div></div><div class="fm-duas"><div class="fm-principal"><section class="bloco"><h2>Trabalho atual</h2>';
	if (t && ["imprimindo", "pausada", "limpar_mesa"].indexOf(imp.estado) >= 0) {
		h += '<div class="fm-job grande">' + foto(t.peca_id, t.cor_hex) + "<div><b>" + E(t.descricao) + "</b><small>mesa " + t.numero + " de " + t.total + " · " + t.quantidade + " peça" + pl_(t.quantidade, "", "s") + ' · <a data-ajuda="farm.ver_pedido" href="/farm/pedidos/' + E(t.pedido_id) + '">pedido #' + E(t.pedido_numero) + "</a> · " + E(t.arquivo) + "</small><small>" +
			E(t.material + " " + (t.cor_nome || "")) + " · " + (t.gramas ? g(t.gramas) : "filamento a medir") + " · " + (t.tempo_s ? horas(t.tempo_s) : "tempo a medir") + "</small></div></div>";
		if (imp.estado != "limpar_mesa") h += '<div class="fm-barra"><i style="width:' + Math.round(t.progresso || 0) + '%"></i></div><div class="fm-prog"><span>' + Math.round(t.progresso || 0) + "% concluído</span><span>resta " + horas(t.resta_s || 0) + "</span></div>";
	} else if (["imprimindo", "pausada"].indexOf(imp.estado) >= 0) {
		// 2.5.110: impressão que não saiu pela fila da Farm (mandada pelo Preparar, pelo pendrive ou pela tela da impressora)
		var vv = ((d.vivo || {}).trabalho || {}), pc = Math.round(vv.progresso || imp.progresso || 0);
		h += '<div class="fm-job grande"><div><b>' + E(vv.descricao || "Impressão em andamento") + "</b><small>Fora da fila da Farm · ao vivo pelo Filuna Slicer</small></div></div>" +
			(pc ? '<div class="fm-barra"><i style="width:' + pc + '%"></i></div><div class="fm-prog"><span>' + pc + "% concluído</span></div>" : "");
	} else h += '<p class="vazio">Nenhuma impressão em andamento.</p>';
	h += '<h3 class="fm-h3">Controle</h3>';
	if (imp.estado == "limpar_mesa") h += '<div class="fm-aviso violeta"><b>' + (t && t.estado == "falhou" ? "Impressão falhou" : "Impressão concluída") + " — limpar a mesa</b><p>A próxima mesa só é enviada depois que você confirmar.</p>" + botao("mesa_limpa", "Mesa limpa, enviar a próxima", { impressora_id: imp.id }, "btn btn-ink btn-sm") + "</div>";
	// 2.5.110: Pausar, Retomar e Cancelar aparecem em toda impressão, também na que não saiu pela Farm (antes sumiam).
	if (imp.estado == "imprimindo" || imp.estado == "pausada") {
		h += '<div class="fm-acoes">' + (imp.estado == "imprimindo" ? botao("pausar", "Pausar", {}, "btn btn-ink btn-sm") : botao("retomar", "Retomar", {}, "btn btn-ink btn-sm")) + botao("cancelar", "Cancelar impressão") +
			(t ? botao("concluir", "Marcar como concluída", { trabalho_id: t.id }) + botao("falhou", "Marcar como falhou", { trabalho_id: t.id }) : "") + "</div>";
		if (d.comando && d.comando.estado == "falhou")
			h += '<div class="fm-aviso"><b>Esta impressora ainda não aceita ' + E(d.comando.comando == "retomar" ? "retomar" : d.comando.comando == "cancelar" ? "cancelar" : "pausar") + ' pelo Filuna.</b><p>O dispositivo ainda não é compatível com esse comando pela rede. Use a tela da impressora.</p></div>';
		else if (d.comando) h += '<p class="fm-nota">Último comando: ' + E(d.comando.comando) + " — " + E({ pendente: "esperando o Filuna Slicer buscar", entregue: "entregue ao Filuna Slicer", feito: "feito" }[d.comando.estado] || "") + " (" + quando(d.comando.atualizado_em) + ").</p>";
	} else if (!t && imp.estado == "offline")
		h += '<p class="fm-nota">Conecte esta impressora no Dispositivo para pausar, retomar ou cancelar pelo Filuna.</p>';
	h += '</section>' + mesaFF(d) + '<section class="bloco"><h2>Fila desta impressora</h2><div class="fm-rola"><table class="tab"><tr><th>Peça · pedido</th><th>Mesa</th><th>Peças</th><th>Filamento</th><th>Tempo</th><th>Estado</th><th></th></tr>';
	(d.fila || []).forEach(function (f, k) {
		h += '<tr><td><span class="fm-peca">' + foto(f.peca_id, f.cor_hex, true) + "<span>" + E(f.descricao) + '<small><a data-ajuda="farm.ver_pedido" href="/farm/pedidos/' + E(f.pedido_id) + '">Pedido #' + E(f.pedido_numero) + "</a> · " + E(f.arquivo) + "</small></span></span></td><td>" + f.numero + " de " + f.total + "</td><td>" + f.quantidade + "</td><td>" + (f.gramas ? g(f.gramas) : "a medir") + "</td><td>" + (f.tempo_s ? horas(f.tempo_s) : "a medir") + "</td><td>" + estado_trab(f, d.bloqueios) + "</td><td>" +
			((f.estado == "aguardando" || f.estado == "enviado") && imp.estado == "livre" && k == 0 ? botao("iniciar", "Comecei a imprimir", { trabalho_id: f.id }) : f.estado == "falhou" ? botao("repetir", "Repetir", { trabalho_id: f.id }) : "") + "</td></tr>";
	});
	if (!(d.fila || []).length) h += '<tr><td colspan="7" class="vazio">Nenhuma mesa esperando nesta impressora.</td></tr>';
	h += '</table></div></section></div><aside class="fm-lado"><section class="bloco"><h2>Bobinas na impressora</h2>';
	(imp.slots || []).forEach(function (s) {
		h += '<form method="post" class="fm-slot-form"><input type="hidden" name="acao" value="carregar"><input type="hidden" name="impressora_id" value="' + E(imp.id) + '"><input type="hidden" name="posicao" value="' + s.posicao + '"><div class="fm-slot">' + cor(s.cor_hex) + "<div><b>Posição " + s.posicao + ": " + E(s.material ? s.material + " " + (s.cor_nome || "") : "vazia") + "</b><small>" +
			(s.bobina_id ? "bobina nº " + E(s.bobina_numero) + " · restam " + g(s.restante_g) : s.material ? "informada pelo Slicer; ligue a uma bobina do estoque para conferir o filamento" : "escolha a bobina") + '</small></div></div><label class="campo"><select name="bobina_id"><option value="">Sem bobina</option>' +
			(d.bobinas || []).map(function (b) { return '<option value="' + E(b.id) + '"' + (b.id == s.bobina_id ? " selected" : "") + ">" + E(b.material + " " + (b.cor_nome || "") + " nº " + b.numero + " · " + g(b.restante_g) + (b.na_impressora && b.id != s.bobina_id ? " · na " + b.na_impressora : "")) + "</option>"; }).join("") +
			'</select></label><button data-ajuda="farm.salvar_bobina" class="btn btn-line btn-sm">Salvar</button></form>';
	});
	h += '<p class="fm-nota">Trocar a bobina aqui libera na hora as mesas que esperavam essa cor. <a data-ajuda="farm.ver_estoque" href="/farm/estoque">Cadastrar bobina</a></p></section>' + (["livre", "offline", "limpar_mesa"].indexOf(imp.estado) >= 0 ? botao("remover", "Remover esta impressora da Farm", {}, "btn btn-line btn-sm btn-block") : "") + "</aside></div>";
	return h;
}

function vEstoque(d) {
	var h = '<div class="cab-pag"><div><h1>Estoque de filamento</h1><p>Cada bobina tem seu número, mesmo quando são iguais. A baixa acontece sozinha ao fim de cada impressão.</p></div></div>';
	if (d.erro) h += '<div class="alerta erro">' + E(d.erro) + "</div>";
	h += '<section class="bloco" style="padding:8px 24px"><div class="fm-rola"><table class="tab"><tr><th>Bobina</th><th>Marca</th><th>Onde está</th><th>Restante</th><th>Na fila</th><th>Preço/kg</th><th>Ajustar</th></tr>';
	(d.bobinas || []).forEach(function (b) {
		h += '<tr><td><span class="fm-cornome">' + cor(b.cor_hex) + "<b>" + E(b.material + " " + (b.cor_nome || "") + " · nº " + b.numero) + '</b></span><small class="fm-bloco">' + (b.nova ? "nova, fechada" : "já usada") + " · " + g(b.peso_inicial_g) + " de fábrica</small></td><td>" + E(b.marca || "—") + "</td><td>" + E(b.na_impressora || "Guardada") + "</td><td><b>" + g(b.restante_g) + "</b></td><td>" +
			(b.reservado_g > b.restante_g ? '<span class="pilula warn">' + g(b.reservado_g) + ": insuficiente</span>" : g(b.reservado_g)) + "</td><td>" + (b.preco_kg ? brl(b.preco_kg) : "—") + '</td><td><form method="post" class="fm-ajuste"><input type="hidden" name="bobina_id" value="' + E(b.id) + '"><label><input name="restante" inputmode="decimal" value="' + Math.round(b.restante_g || 0) + '"></label><button data-ajuda="farm.ajustar_bobina" class="btn btn-line btn-sm" name="acao" value="ajustar">Salvar</button><button data-ajuda="farm.bobina_acabou" class="btn btn-line btn-sm" name="acao" value="retirar">Acabou</button></form></td></tr>';
	});
	if (!(d.bobinas || []).length) h += '<tr><td colspan="7" class="vazio">Nenhuma bobina cadastrada.</td></tr>';
	h += '</table></div></section><section class="bloco"><h2>Cadastrar bobina</h2><form method="post" class="fm-form"><input type="hidden" name="acao" value="adicionar"><label class="campo"><span>Material</span><select name="material">' + (d.materiais || W.MATERIAIS).map(function (m) { return "<option>" + E(m) + "</option>"; }).join("") + "</select></label>" +
		'<label class="campo"><span>Cor</span><input type="color" name="cor_hex" value="#1E1E1E" class="fm-cor-campo"></label><label class="campo"><span>Nome da cor (opcional)</span><input name="cor_nome" maxlength="30" placeholder="Ex.: Preto fosco"></label><label class="campo"><span>Marca (opcional)</span><input name="marca" maxlength="40"></label>' +
		'<label class="campo"><span>Peso da bobina cheia (g)</span><input name="peso" inputmode="decimal" value="1000"></label><label class="campo"><span>Preço por kg (' + (window.Filuna && Filuna.simbolo ? Filuna.simbolo() : "R$") + ', opcional)</span><input name="preco_kg" inputmode="decimal" placeholder="' + (window.Filuna && Filuna.moeda && Filuna.moeda() == "USD" ? "25.00" : window.Filuna && Filuna.moeda && Filuna.moeda() != "BRL" && Filuna.valorCampo ? Filuna.valorCampo(Filuna.precoExemploKg()) : "120") + '"></label><label class="campo"><span>Quantas bobinas iguais</span><input type="number" name="quantidade" min="1" max="50" value="1"></label>' +
		'<label class="campo"><span>Já usada? Gramas que restam</span><input name="restante" inputmode="decimal" placeholder="Deixe vazio se for nova"></label><label class="check fm-check"><input type="checkbox" name="usada" value="1"> A bobina já foi usada (vale o restante informado)</label><div class="fm-form-fim"><button data-ajuda="farm.cadastrar_bobina" class="btn btn-ink">Cadastrar</button></div></form></section>';
	h += '<section class="bloco" style="padding:8px 24px"><table class="tab"><tr><th>Quando</th><th>Bobina</th><th>Motivo</th><th>Filamento</th><th>Purga</th></tr>';
	(d.movimentos || []).forEach(function (mv) { h += "<tr><td>" + quando(mv.em) + "</td><td>" + E(mv.material + " " + (mv.cor_nome || "") + " · nº " + mv.numero) + "</td><td>" + E(mv.descricao ? mv.descricao + " · " + mv.arquivo : "Ajuste manual") + "</td><td>" + g(mv.gramas) + "</td><td>" + g(mv.purga_g) + "</td></tr>"; });
	if (!(d.movimentos || []).length) h += '<tr><td colspan="5" class="vazio">Nenhuma baixa ainda.</td></tr>';
	return h + "</table></section>";
}
window.FarmTelas = { vPainel: vPainel, vImpressoras: vImpressoras, vImpressora: vImpressora, vEstoque: vEstoque, etapas: etapas, linha: linha, botao: botao, foto: foto, cor: cor, estado_imp: estado_imp,
	estado_trab: estado_trab, acao_correcao: acao_correcao, sem_plano: sem_plano, pq: pq, ou: ou, unicos: unicos, horas: horas, g: g, brl: brl, cm: cm, quando: quando, pl_: pl_, E: E, st: st, tela: tela };
})();
