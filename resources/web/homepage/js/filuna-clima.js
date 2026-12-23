/* Filuna — widget da saudação da Início (pedido do dono, 09/12/2026; prévia aprovada): o cartão "Bom dia" vira um
 * widget com a hora (com segundos), a temperatura, o clima da cidade e as próximas horas. Quando chove, gotas caem no
 * cartão; o fundo muda com o tempo e com a noite. A cidade é a aproximada pela conexão, e os dados vêm do servidor
 * Filuna (GET /api/slicer/v1/clima: base DB-IP para a cidade e MET Norway para o tempo, atualiza a cada 15 min).
 * A terceira linha do cartão (resumo) ganha o vencimento do plano (filuna-inicio.js, fiSaudacao). */
var FC = { dados: null, quando: 0 };

var FC_ICONES = {
	sol: '<svg viewBox="0 0 48 48"><circle cx="24" cy="24" r="9" fill="#FFD166"/><g stroke="#FFD166" stroke-width="3" stroke-linecap="round"><path d="M24 4v6M24 38v6M4 24h6M38 24h6M9.9 9.9l4.2 4.2M33.9 33.9l4.2 4.2M9.9 38.1l4.2-4.2M33.9 14.1l4.2-4.2"/></g></svg>',
	lua: '<svg viewBox="0 0 48 48"><path d="M30 6a16 16 0 1 0 12 26A18 18 0 0 1 30 6z" fill="#F4F1FA"/></svg>',
	sol_nuvem: '<svg viewBox="0 0 48 48"><circle cx="17" cy="17" r="8" fill="#FFD166"/><path d="M15 38h20a8 8 0 0 0 0-16 11 11 0 0 0-21 3 7 7 0 0 0 1 13z" fill="#fff"/></svg>',
	nuvem: '<svg viewBox="0 0 48 48"><path d="M13 36h22a9 9 0 0 0 0-18 12 12 0 0 0-23 3 8 8 0 0 0 1 15z" fill="#fff"/></svg>',
	chuva: '<svg viewBox="0 0 48 48"><path d="M12 28h22a8 8 0 0 0 0-16 11 11 0 0 0-21 3 7 7 0 0 0-1 13z" fill="#fff"/><path d="M16 33l-2 6M24 33l-2 6M32 33l-2 6" stroke="#9CD4FF" stroke-width="2.5" stroke-linecap="round"/></svg>',
	trovoada: '<svg viewBox="0 0 48 48"><path d="M12 26h22a8 8 0 0 0 0-16 11 11 0 0 0-21 3 7 7 0 0 0-1 13z" fill="#fff"/><path d="M25 28l-5 9h6l-3 8 9-12h-6l3-5z" fill="#FFD166"/></svg>',
	neve: '<svg viewBox="0 0 48 48"><path d="M12 26h22a8 8 0 0 0 0-16 11 11 0 0 0-21 3 7 7 0 0 0-1 13z" fill="#fff"/><g fill="#fff"><circle cx="16" cy="35" r="2"/><circle cx="24" cy="39" r="2"/><circle cx="32" cy="35" r="2"/></g></svg>',
	neblina: '<svg viewBox="0 0 48 48"><g stroke="#fff" stroke-width="3" stroke-linecap="round" opacity=".9"><path d="M8 18h32M6 26h36M10 34h28"/></g></svg>'
};
// fundo do cartão conforme o tempo e a hora
function fcFundo(icone, noite) {
	if (noite) return icone == "chuva" || icone == "trovoada" ? "linear-gradient(160deg,#1F2740,#2E3556 60%,#433B6B)" : "linear-gradient(160deg,#141B33,#26305A 60%,#4B3C7A)";
	if (icone == "sol") return "linear-gradient(160deg,#FF8A3D,#FF5C8A 55%,#7B4BFF)";
	if (icone == "sol_nuvem") return "linear-gradient(160deg,#4F8DEB,#6C7FE0 55%,#9C6BE6)";
	if (icone == "chuva" || icone == "trovoada") return "linear-gradient(160deg,#3B4A6B,#56638A 55%,#7B6FA8)";
	if (icone == "neve") return "linear-gradient(160deg,#7C93B8,#9FB3D1 60%,#B9A9DA)";
	return "linear-gradient(160deg,#55607A,#6E7895 55%,#8C80B0)";
}
function fcMontar() {
	if (document.getElementById("FcWidget")) return;
	var ola = document.querySelector(".FiTopo .FiOla");
	if (!ola) return;
	var w = document.createElement("div");
	w.id = "FcWidget"; w.className = "FcWidget";
	ola.parentNode.insertBefore(w, ola);
	w.innerHTML = '<div class="FcCeu" id="FcCeu" aria-hidden="true"></div><div class="FcEsq"></div>' +
		'<div class="FcDir"><div class="FcRelogio" id="FcRelogio"></div><div class="FcTemp" id="FcTemp"></div><div class="FcProx" id="FcProx"></div></div>';
	w.querySelector(".FcEsq").appendChild(ola);
	fcRelogio();
	setInterval(fcRelogio, 1000);
}
function fcRelogio() {
	var d = new Date(), z = function (n) { return ("0" + n).slice(-2); };
	var el = document.getElementById("FcRelogio");
	if (el) el.innerHTML = z(d.getHours()) + ":" + z(d.getMinutes()) + "<small>:" + z(d.getSeconds()) + "</small>";
}
// chuva: gotas caindo (quantidade pela força da chuva); neve: flocos; respeita "reduzir movimento"
function fcCeu(icone, mm) {
	var ceu = document.getElementById("FcCeu");
	if (!ceu) return;
	var parado = window.matchMedia && window.matchMedia("(prefers-reduced-motion: reduce)").matches;
	var tipo = icone == "chuva" || icone == "trovoada" ? "gota" : icone == "neve" ? "floco" : "";
	var marca = tipo + (mm > 2 ? "+" : "") + (icone == "trovoada" ? "!" : "");
	if (ceu.getAttribute("data-tipo") == marca) return;
	ceu.setAttribute("data-tipo", marca);
	ceu.innerHTML = "";
	if (!tipo || parado) return;
	var n = tipo == "gota" ? (mm > 2 ? 90 : 55) : 40;
	for (var i = 0; i < n; i++) {
		var g = document.createElement("i");
		g.className = tipo;
		g.style.left = (Math.random() * 100) + "%";
		g.style.animationDuration = (tipo == "gota" ? 0.55 + Math.random() * 0.5 : 3 + Math.random() * 3) + "s";
		g.style.animationDelay = (-Math.random() * 3) + "s";
		ceu.appendChild(g);
	}
	if (icone == "trovoada") ceu.insertAdjacentHTML("beforeend", '<b class="raio"></b>');
}
// O servidor manda o tempo em português ("Nublado"...): nas telas em inglês e espanhol o texto e a umidade seguem o
// idioma do programa (sem mudar nada em português).
var FC_TEXTOS = {
	"Céu limpo": ["Clear sky", "Cielo despejado"], "Poucas nuvens": ["Few clouds", "Pocas nubes"],
	"Parcialmente nublado": ["Partly cloudy", "Parcialmente nublado"], "Nublado": ["Cloudy", "Nublado"],
	"Neblina": ["Fog", "Niebla"], "Pancadas fracas": ["Light showers", "Chubascos débiles"],
	"Pancadas fortes": ["Heavy showers", "Chubascos fuertes"], "Pancadas de chuva": ["Rain showers", "Chubascos"],
	"Chuva fraca": ["Light rain", "Lluvia débil"], "Chuva forte": ["Heavy rain", "Lluvia fuerte"], "Chuva": ["Rain", "Lluvia"],
	"Trovoadas": ["Thunderstorms", "Tormentas"], "Chuva com neve": ["Sleet", "Aguanieve"], "Neve": ["Snow", "Nieve"],
	"umidade": ["humidity", "humedad"], "clima indisponível agora": ["weather unavailable right now", "clima no disponible ahora"]
};
function fcIdioma() { return window.FilunaI18n && typeof FilunaI18n.idioma == "function" ? FilunaI18n.idioma() : "pt"; }
function fcT(s) {
	var i = fcIdioma() == "en" ? 0 : fcIdioma() == "es" ? 1 : -1, t = FC_TEXTOS[s];
	return i >= 0 && t ? t[i] : s;
}
function fcDesenhar() {
	var w = document.getElementById("FcWidget"), d = FC.dados;
	if (!w) return;
	if (!d || !d.agora) {
		w.style.background = fcFundo("nuvem", new Date().getHours() < 6 || new Date().getHours() >= 19);
		$("#FcTemp").html(d && d.cidade ? '<div class="cond"><b>' + FlEsc(d.cidade) + "</b><br>" + FlEsc(fcT("clima indisponível agora")) + "</div>" : "");
		$("#FcProx").html(""); fcCeu("", 0);
		return;
	}
	var a = d.agora, ic = a.noite && (a.icone == "sol" || a.icone == "sol_nuvem") ? (a.icone == "sol" ? "lua" : "sol_nuvem") : a.icone;
	w.style.background = fcFundo(a.icone, a.noite);
	$("#FcTemp").html('<span class="ic">' + (FC_ICONES[ic] || FC_ICONES.nuvem) + "</span><b>" + a.temp + '°</b><div class="cond">' + FlEsc(fcT(a.texto)) +
		"<br>" + FlEsc(d.cidade || "") + (a.umidade ? " · " + fcT("umidade") + " " + a.umidade + "%" : "") + "</div>").attr("title", d.atribuicao || "");
	$("#FcProx").html((d.proximas || []).map(function (p) {
		var h = new Date(p.hora); return "<span>" + ("0" + h.getHours()).slice(-2) + "h<em>" + p.temp + "°</em></span>";
	}).join(""));
	fcCeu(a.icone, +a.chuva_mm || 0);
}
function fcBuscar() {
	if (Date.now() - FC.quando < 15 * 60 * 1000 && FC.dados) return fcDesenhar();
	FC.quando = Date.now();
	fetch("https://filuna3d.com/api/slicer/v1/clima").then(function (r) { return r.json(); })
		.then(function (d) { FC.dados = d; fcDesenhar(); }, function () { FC.dados = null; fcDesenhar(); });
}
$(function () {
	fcMontar();
	fcDesenhar();
	fcBuscar();
	setInterval(fcBuscar, 60 * 1000);
});
