/* Filuna — Início do visual aprovado (02/12/2026): quatro cartões de resumo, só com o que o programa e a conta já
 * informam (nada de exemplo). O menu lateral agora é do programa; a conta fica à direita enquanto não há ninguém
 * conectado e, com a conta ligada, a versão e o "Procurar atualização" descem para o pé da Início. */
var FN_IC = {
	estoque: '<svg viewBox="0 0 24 24"><ellipse cx="12" cy="6" rx="7" ry="2.5"/><path d="M5 6v12c0 1.400 3.1 2.500 7 2.500s7-1.100 7-2.500V6M5 12c0 1.400 3.1 2.500 7 2.500s7-1.100 7-2.500"/></svg>',
	imp: '<svg viewBox="0 0 24 24"><rect x="4" y="3" width="16" height="18" rx="3"/><path d="M8 7h8M7 17h10M12 7v5"/></svg>',
	dia: '<svg viewBox="0 0 24 24"><rect x="3.5" y="5" width="17" height="15" rx="3"/><path d="M3.500 10h17M8 3v4M16 3v4"/></svg>',
	venda: '<svg viewBox="0 0 24 24"><path d="M3 4h2l2.500 11h11L21 7H6.500"/><circle cx="9" cy="19.500" r="1.500"/><circle cx="17" cy="19.500" r="1.500"/></svg>'
};
function fnCartao(cor, ic, nome, valor, sub, aba, secao) {
	return '<a class="FiCard FnKpi" data-ajuda="inicio.resumo" onclick="FlAbrirAba(\'' + aba + "', '" + (secao || "") + '\')"><span class="ic ' + cor + '">' + FN_IC[ic] + '</span><span class="t"><small>' + nome + "</small><b>" + FlEsc(valor) + "</b><em>" + FlEsc(sub) + "</em></span></a>";
}
function fnResumo() {
	if (typeof FI == "undefined") return;
	var ativas = FI.bobinas.filter(function (x) { return x.estado == "lacrada" || x.estado == "em_uso"; });
	var g = ativas.reduce(function (a, x) { return a + x.restante_g; }, 0), baixas = ativas.filter(function (x) { return x.restante_g < 150; }).length;
	var imps = (FI.estado || {}).impressoras || [], lig = imps.filter(function (i) { return i.ligada; }).length;
	var impr = imps.filter(function (i) { return i.estado == "imprimindo"; }).length;
	var d = (window.FD && FD.dados) || null, v = d && d.vendas;
	var h = fnCartao("violeta", "estoque", "Estoque", ativas.length ? Filuna.gramas(g) : "vazio", ativas.length ? ativas.length + (ativas.length == 1 ? " bobina" : " bobinas") + (baixas ? " · " + baixas + " acabando" : "") : "cadastre as bobinas", "filuna.espaco", "estoque");
	h += fnCartao("azul", "imp", "Impressoras", imps.length ? lig + " de " + imps.length : "nenhuma", imps.length ? (impr ? impr + " imprimindo" : "ligadas") : "conecte a sua", "filuna.dispositivo");
	h += fnCartao("verde", "dia", "Agenda de hoje", d ? String(d.agenda_total || (d.agenda || []).length) : "—", d ? "itens marcados" : "entre na conta para ver", "filuna.farm");
	h += fnCartao("laranja", "venda", "Vendas hoje", v && v.conectado ? String((v.vendas_hoje || []).length) : "—", v && v.conectado ? "Mercado Livre" : "loja não conectada", "filuna.loja", "loja:vendas");
	$("#FnKpis").html(h);
	var n = function (e) { return imps.filter(function (i) { return i.estado == e; }).length; };
	$("#FnImpChips").html((impr ? '<i class="ok">' + impr + " imprimindo</i>" : "") + (n("pausada") ? '<i class="al">' + n("pausada") + " pausada</i>" : "") + (n("limpar_mesa") ? '<i class="al">' + n("limpar_mesa") + " para limpar</i>" : ""));
	var s = new Date().toLocaleDateString(FlLocal(), { weekday: "long", day: "numeric", month: "long" });
	$("#FnData").text(s.charAt(0).toUpperCase() + s.slice(1));
}
$(function () {
	$("#FiOla").after('<p id="FnData"></p>');
	var conta = function () {
		var ligado = !$("#FlLigado").prop("hidden");
		$("body").toggleClass("fn-ligado", ligado);
		var r = document.getElementById("FlRodape"), alvo = document.getElementById(ligado ? "ContentBoard" : "LeftBoard");
		if (r && alvo && r.parentNode !== alvo) alvo.appendChild(r);
	};
	conta();
	fnResumo();
	setInterval(function () { conta(); fnResumo(); }, 3000);
});
