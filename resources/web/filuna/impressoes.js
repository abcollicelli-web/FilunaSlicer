// Meu espaço › Minhas impressões (2.5.114). Cada envio para imprimir vira uma ficha: tempo, filamento em gramas,
// metros e custo, os perfis usados, a baixa do estoque e o vídeo (câmera e estúdio). Daqui o cliente reimprime no
// fatiador e leva a peça para vender no Mercado Livre (o catálogo, projeto.html, publica).
// Dados: ação nativa impressoes.listar (banco deste computador + o que o envio guardou); vídeos: /timelapses do site,
// quando a conta tem. Usa o que a página meu-espaco.html já tem: st, el(), titulo(), E, abrirSecao(), menu().
(function () {
	var CHAVE_VISTO = "filuna.impressoes.visto";
	var ui = { filtro: "todas", busca: "", sel: null, aba: "estudio", lista: [], videos: {}, mini: {}, bobTipos: {} };

	var CSS = "<style>" +
		".mi-topo{display:flex;justify-content:space-between;align-items:flex-end;gap:16px;flex-wrap:wrap}" +
		".mi-kpis{display:grid;grid-template-columns:repeat(4,1fr);gap:12px;margin:18px 0 6px}@media(max-width:1100px){.mi-kpis{grid-template-columns:1fr 1fr}}" +
		".mi-kpis .kp{background:#fff;border:1px solid var(--line);border-radius:16px;padding:13px 16px}.mi-kpis span{font-size:12.5px;font-weight:600;color:var(--ink2)}" +
		".mi-kpis b{display:block;font-size:24px;font-weight:800;letter-spacing:-.02em;margin:2px 0}.mi-kpis small{color:var(--muted);font-size:12px}" +
		".mi-barra{display:flex;justify-content:space-between;align-items:center;gap:12px;flex-wrap:wrap;margin:14px 0 12px}" +
		".mi-chips{display:flex;gap:6px;flex-wrap:wrap}.mi-chips button{border:1px solid var(--line);background:#fff;border-radius:999px;padding:6px 14px;font-weight:600;font-size:13px;color:var(--ink2);cursor:pointer}" +
		".mi-chips button.on{background:var(--rose);border-color:#F2B8CF;color:var(--magenta-deep)}.mi-chips em{font-style:normal;opacity:.7;margin-left:4px}" +
		"#miBusca{width:240px;max-width:100%;padding:8px 12px;border:1px solid var(--line);border-radius:12px}" +
		".mi{display:grid;grid-template-columns:300px minmax(0,1fr);gap:18px;align-items:start}@media(max-width:1000px){.mi{grid-template-columns:1fr}}" +
		".mi-lista{display:flex;flex-direction:column;gap:8px;max-height:calc(100vh - 290px);overflow:auto;padding-right:4px}" +
		".mi-it{display:flex;gap:11px;align-items:center;text-align:left;width:100%;background:#fff;border:1px solid var(--line);border-radius:14px;padding:9px;cursor:pointer}" +
		".mi-it:hover{border-color:#d9d2c8}.mi-it.on{border-color:var(--magenta-deep);box-shadow:0 0 0 3px #FCE3EE}" +
		".mi-th{width:58px;height:58px;border-radius:11px;background:radial-gradient(120% 90% at 50% 35%,#fff,#ECE6DE);flex:none;display:flex;align-items:center;justify-content:center;overflow:hidden;color:#C9C0B4}" +
		".mi-th img{width:92%;height:92%;object-fit:contain}.mi-it .n{font-weight:700;font-size:14px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}" +
		".mi-it .s{font-size:12px;color:var(--muted);white-space:nowrap;overflow:hidden;text-overflow:ellipsis}.mi-it .tx{min-width:0;flex:1}" +
		".mi-st{display:inline-flex;align-items:center;gap:5px;font-size:11.5px;font-weight:700;border-radius:7px;padding:2px 8px;margin-top:5px}" +
		".mi-st:before{content:'';width:7px;height:7px;border-radius:50%;background:currentColor}" +
		".mi-st.ok{background:#E7F6EC;color:#13723F}.mi-st.anda{background:#FCE3EE;color:#A3145A}.mi-st.ruim{background:#FFF0E6;color:#B4541A}.mi-st.cinza{background:#F2EEE8;color:#7B746B}" +
		".mi-novo{font-size:10.5px;font-weight:800;color:#fff;background:var(--magenta-deep);border-radius:6px;padding:1px 6px;margin-left:6px;vertical-align:2px}" +
		".mi-ficha{background:#fff;border:1px solid var(--line);border-radius:18px;overflow:hidden}" +
		".mi-cab{display:grid;grid-template-columns:minmax(0,430px) minmax(0,1fr);gap:20px;padding:18px}@media(max-width:1250px){.mi-cab{grid-template-columns:1fr}}" +
		".mi-video{border-radius:14px;overflow:hidden;background:#15121A;position:relative;aspect-ratio:1/1;display:flex;align-items:center;justify-content:center}" +
		".mi-video video,.mi-video img.fundo{width:100%;height:100%;object-fit:cover;display:block}" +
		".mi-video .vazio-v{position:absolute;inset:0;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:10px;text-align:center;padding:24px;color:#EDE7F3;background:radial-gradient(90% 70% at 50% 40%,#2B2433,#15121A)}" +
		".mi-video .vazio-v img{width:46%;max-height:46%;object-fit:contain;opacity:.92;filter:drop-shadow(0 10px 18px rgba(0,0,0,.45))}.mi-video .vazio-v b{font-size:15px}.mi-video .vazio-v span{font-size:12.5px;color:#BDB3C9;max-width:300px}" +
		".mi-video .barra-p{width:60%;height:6px;border-radius:6px;background:#3A3242;overflow:hidden}.mi-video .barra-p i{display:block;height:100%;background:linear-gradient(90deg,#FF2E8A,#FF6B1A)}" +
		".mi-vabas{display:flex;gap:4px;padding:4px;border:1px solid var(--line);border-radius:12px;background:var(--side);margin-bottom:10px;width:max-content}" +
		".mi-vabas button{border:0;background:none;border-radius:9px;padding:7px 14px;font-weight:700;font-size:13px;color:var(--ink2);cursor:pointer}.mi-vabas button.on{background:#fff;color:var(--ink);box-shadow:0 1px 3px rgba(0,0,0,.08)}" +
		".mi-vrod{display:flex;justify-content:space-between;align-items:center;gap:8px;margin-top:10px;flex-wrap:wrap}.mi-prazo{font-size:12px;font-weight:700;color:#7A5B00;background:#FFF6D9;border-radius:8px;padding:4px 9px}" +
		".mi-nome{font-size:26px;font-weight:800;letter-spacing:-.02em;line-height:1.15}.mi-sub{color:var(--ink2);font-size:13.5px;margin:6px 0 14px}" +
		".mi-num{display:grid;grid-template-columns:1fr 1fr;gap:10px}.mi-num>div{background:var(--side);border:1px solid var(--line);border-radius:13px;padding:11px 13px}" +
		".mi-num span{font-size:12px;color:var(--muted);font-weight:600}.mi-num b{display:block;font-size:19px;font-weight:800;margin-top:2px}.mi-num small{font-size:11.5px;color:var(--muted)}" +
		".mi-acoes{display:flex;gap:10px;flex-wrap:wrap;margin-top:14px}.mi-acoes .btn{display:inline-flex;align-items:center;gap:8px}.mi-acoes .ic{width:17px;height:17px}" +
		".mi-ml{background:#FFE600;border-color:#F2D600;color:#2D3277}.mi-ml:hover{background:#FFEB33}" +
		".mi-dentro{border-top:1px solid var(--line);margin-top:16px;padding-top:14px}.mi-dentro h4,.mi-sec h4{font-size:12px;letter-spacing:.1em;text-transform:uppercase;color:var(--muted);margin:0 0 8px}" +
		".mi-sec{border-top:1px solid var(--line);padding:16px 18px}.mi-sec h4{font-size:12px;letter-spacing:.1em;text-transform:uppercase;color:var(--muted);margin:0 0 10px}" +
		".mi-fil{display:flex;gap:12px;align-items:center;padding:10px 0;border-bottom:1px dashed var(--line)}.mi-fil:last-child{border-bottom:0}" +
		".mi-fil .t{font-weight:700}.mi-fil .s{font-size:12.5px;color:var(--ink2);margin-top:2px}.mi-fil .v{margin-left:auto;text-align:right;white-space:nowrap}.mi-fil .v b{display:block}.mi-fil .v span{font-size:12px;color:var(--muted)}" +
		".mi-perf{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:8px}@media(max-width:1350px){.mi-perf{grid-template-columns:1fr}}" +
		".mi-perf>div{border:1px solid var(--line);border-radius:12px;padding:10px 12px;min-width:0}.mi-perf span{font-size:11.5px;color:var(--muted);font-weight:700}.mi-perf b{display:block;font-size:13.5px;margin-top:3px;overflow-wrap:anywhere}" +
		".mi-linha{display:flex;align-items:center;gap:0;margin-top:2px}.mi-linha .p{display:flex;flex-direction:column;align-items:center;gap:4px;font-size:12px;color:var(--ink2);min-width:90px;text-align:center}" +
		".mi-linha .p i{width:12px;height:12px;border-radius:50%;background:var(--magenta-deep);box-shadow:0 0 0 4px #FCE3EE}.mi-linha .p.cinza i{background:#CFC8BE;box-shadow:0 0 0 4px #F2EEE8}" +
		".mi-linha .p b{color:var(--ink);font-size:12.5px}.mi-linha .tr{flex:1;height:2px;background:linear-gradient(90deg,var(--magenta-deep),#F2B8CF);margin:0 -20px 22px}" +
		".mi-nota{font-size:12px;color:var(--muted);padding:0 18px 16px}" +
		".mi-vazio{background:#fff;border:1px dashed #DCD5CC;border-radius:18px;padding:40px 24px;text-align:center}.mi-vazio .h1{font-size:22px}" +
		"</style>";

	var IC = {
		reimprimir: '<svg class="ic" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><path d="M4 12a8 8 0 0 1 14-5.3M20 12a8 8 0 0 1-14 5.3"/><path d="M18 3v4h-4M6 21v-4h4"/></svg>',
		vender: '<svg class="ic" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linejoin="round"><path d="M4.5 9.5 6 4.5h12l1.5 5M4.5 9.5h15v10h-15zM9 19.5v-5h6v5"/></svg>',
		baixar: '<svg class="ic" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><path d="M12 4v11M7.5 10.5 12 15l4.5-4.5M5 19.5h14"/></svg>',
		postar: '<svg class="ic" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linejoin="round"><rect x="4" y="4" width="16" height="16" rx="5"/><circle cx="12" cy="12" r="3.6"/><circle cx="16.8" cy="7.2" r=".6" fill="currentColor"/></svg>',
		peca: '<svg viewBox="0 0 24 24" width="26" height="26" fill="none" stroke="currentColor" stroke-width="1.6"><path d="M12 3l8 4.5v9L12 21l-8-4.5v-9z"/><path d="M4 7.5l8 4.5 8-4.5M12 12v9"/></svg>'
	};

	function lerVisto() { try { return localStorage.getItem(CHAVE_VISTO) || ""; } catch (e) { return ""; } }
	function marcarVisto(iso) { try { localStorage.setItem(CHAVE_VISTO, iso); } catch (e) {} }
	function data(iso) { var d = new Date(iso); return isNaN(d) ? null : d; }
	function mesmoDia(a, b) { return a.getFullYear() == b.getFullYear() && a.getMonth() == b.getMonth() && a.getDate() == b.getDate(); }
	function hora(d) { return d.toLocaleTimeString(Filuna.local(), { hour: "2-digit", minute: "2-digit" }); }
	function quando(iso) {
		var d = data(iso); if (!d) return "";
		var hoje = new Date(), ontem = new Date(Date.now() - 864e5);
		if (mesmoDia(d, hoje)) return "Hoje, " + hora(d);
		if (mesmoDia(d, ontem)) return "Ontem, " + hora(d);
		if (mesmoDia(d, new Date(Date.now() + 864e5))) return "Amanhã, " + hora(d);
		return d.toLocaleDateString(Filuna.local(), { day: "2-digit", month: "2-digit" }) + ", " + hora(d);
	}
	function diaCurto(d) {
		if (mesmoDia(d, new Date())) return "Hoje";
		if (mesmoDia(d, new Date(Date.now() - 864e5))) return "Ontem";
		if (mesmoDia(d, new Date(Date.now() + 864e5))) return "Amanhã";
		return d.toLocaleDateString(Filuna.local(), { day: "2-digit", month: "2-digit" });
	}
	function decimal(n, casas) { return Number(n || 0).toLocaleString(Filuna.local(), { minimumFractionDigits: casas, maximumFractionDigits: casas }); }
	function tempoLongo(s) {
		s = Math.max(0, Math.round(s || 0)); var h = Math.floor(s / 3600), m = Math.round((s % 3600) / 60);
		if (m == 60) { h++; m = 0; }
		return h ? h + " h" + (m ? " " + m + " min" : "") : m + " min";
	}
	function emAndamento(t) { return t.estado == "enviado" || t.estado == "imprimindo" || t.estado == "fatiado"; }
	function grupoEstado(t) { return emAndamento(t) ? "andamento" : t.estado == "concluido" ? "terminadas" : "paradas"; }
	function textoEstado(t) {
		return { concluido: "terminou sem erro", cancelado: "cancelada", falhou: "parou com falha", imprimindo: "imprimindo agora", enviado: "imprimindo agora", fatiado: "esperando para imprimir" }[t.estado] || t.estado;
	}
	function detalhe(t) { return t.detalhe || {}; }
	function filamentos(t) { return detalhe(t).filamentos || []; }
	function gramasDe(t) { return emAndamento(t) ? t.previsto_g : (t.real_g || t.previsto_g); }
	function metrosDe(t) { return filamentos(t).reduce(function (a, f) { return a + (+f.metros || 0); }, 0); }
	function tempoDe(t) { return t.tempo_real_s != null ? t.tempo_real_s : t.tempo_previsto_s != null ? t.tempo_previsto_s : detalhe(t).tempo_previsto_s; }
	function custoDe(t) {
		var c = detalhe(t).custo_centavos; if (c == null) return null;
		// a ficha guarda o custo previsto; parada no meio custa a parte que imprimiu
		if (!emAndamento(t) && t.previsto_g > 0 && t.real_g != null && t.real_g >= 0 && t.estado != "concluido") c = c * Math.min(1, t.real_g / t.previsto_g);
		return c / 100;
	}
	function bobinaDe(t, i) { var b = (t.bobinas || [])[i]; return b && b.id ? b : null; }
	function corDe(f, b) { return (b && b.tipo && b.tipo.cor_hex) || f.cor_hex || "#CFC8BE"; }

	// Vídeo de cada impressão: { estudio: {estado, url, progresso, expira_em}, camera: {...} }. Sem conta ou sem
	// resposta do site, a ficha mostra a peça e diz que o vídeo não foi gravado.
	function video(t, aba) { var v = ui.videos[t.id] || {}; return v[aba] || null; }
	function chipVideo(t) {
		var e = video(t, "estudio"), c = video(t, "camera");
		if ((e && e.estado == "pronto") || (c && c.estado == "pronto")) return ["ok", "Vídeo pronto"];
		if ((e && e.estado == "montando") || (c && c.estado == "montando")) return ["anda", "Montando o vídeo" + (e && e.progresso ? " · " + Math.round(e.progresso) + "%" : "")];
		if ((e && e.estado == "expirou") || (c && c.estado == "expirou")) return ["cinza", "Vídeo expirou · ficha guardada"];
		if (emAndamento(t)) return ["anda", "Imprimindo agora"];
		if (t.estado == "concluido") return ["ok", "Terminou"];
		return ["ruim", t.estado == "cancelado" ? "Cancelada" : "Parou com falha"];
	}

	function miniatura(t, alvo) {
		var ok = function (src) { document.querySelectorAll('[data-mini="' + t.id + '"]').forEach(function (x) { x.innerHTML = src ? '<img alt="" src="' + E(src) + '">' : IC.peca; });
			var cx = src && ui.sel == t.id && document.querySelector("#miFicha .mi-video");   // a foto chegou depois da ficha
			if (cx) { var vd = cx.querySelector("video"), ic = cx.querySelector(".vazio-v"); if (vd) vd.poster = src; else if (ic && !ic.querySelector("img")) cx.innerHTML = areaVideo(t); } };
		if (ui.mini[t.id] !== undefined) return ok(ui.mini[t.id]);
		if (!detalhe(t).miniatura) { ui.mini[t.id] = null; return ok(null); }
		ui.mini[t.id] = null;
		Filuna.nativo("impressoes.miniatura", { id: t.id }).then(function (r) { ui.mini[t.id] = r.imagem || null; ok(ui.mini[t.id]); }, function () {});
	}

	function filtradas() {
		var b = ui.busca.trim().toLowerCase();
		return ui.lista.filter(function (t) {
			if (ui.filtro != "todas" && grupoEstado(t) != ui.filtro) return false;
			return !b || ((t.produto || "") + " " + (t.impressora || "")).toLowerCase().indexOf(b) >= 0;
		});
	}

	function resumoMes() {
		var agora = new Date(), mes = ui.lista.filter(function (t) { var d = data(t.criado_em); return d && d.getMonth() == agora.getMonth() && d.getFullYear() == agora.getFullYear(); });
		var s = 0, g = 0, m = 0, c = 0, temCusto = false;
		mes.forEach(function (t) { s += +tempoDe(t) || 0; g += +gramasDe(t) || 0; m += metrosDe(t); var x = custoDe(t); if (x != null) { c += x; temCusto = true; } });
		var ok = mes.filter(function (t) { return t.estado == "concluido"; }).length, fim = mes.filter(function (t) { return !emAndamento(t); }).length;
		var nomeMes = agora.toLocaleDateString(Filuna.local(), { month: "long" });
		return '<div class="mi-kpis">' +
			'<div class="kp"><span>Impressões em ' + E(nomeMes) + "</span><b>" + mes.length + "</b><small>" + (fim ? Math.round(ok * 100 / fim) + "% terminaram sem erro" : "nenhuma terminou ainda") + "</small></div>" +
			'<div class="kp"><span>Tempo imprimindo</span><b>' + tempoLongo(s) + "</b><small>somando todas do mês</small></div>" +
			'<div class="kp"><span>Filamento gasto</span><b>' + Filuna.gramas(g) + "</b><small>" + (m ? decimal(m, 1) + " m de fio" : "metros aparecem nas novas") + "</small></div>" +
			'<div class="kp"><span>Custo em filamento</span><b>' + (temCusto ? Filuna.dinheiro(c) : "—") + "</b><small>" + (temCusto ? "pelo preço das suas bobinas" : "cadastre o preço das bobinas") + "</small></div></div>";
	}

	function itemLista(t, visto) {
		var ch = chipVideo(t), novo = visto && t.criado_em > visto;
		return '<button class="mi-it' + (ui.sel == t.id ? " on" : "") + '" data-mi="' + E(t.id) + '" data-ajuda="espaco.impressoes.abrir">' +
			'<span class="mi-th" data-mini="' + E(t.id) + '">' + IC.peca + '</span><span class="tx"><span class="n" style="display:block"><span' + (t.produto ? ' translate="no"' : "") + ">" + E(t.produto || "Peça sem nome") + "</span>" +
			(novo ? '<span class="mi-novo">nova</span>' : "") + '</span><span class="s" style="display:block">' + (data(t.criado_em) ? "<span>" + E(diaCurto(data(t.criado_em))) + "</span> <span translate=\"no\">" + E(hora(data(t.criado_em))) + "</span>" : "") + (t.impressora ? " · <span translate=\"no\">" + E(t.impressora) + "</span>" : "") +
			'</span><span class="mi-st ' + ch[0] + '">' + E(ch[1]) + "</span></span></button>";
	}

	function areaVideo(t) {
		var v = video(t, ui.aba), mini = ui.mini[t.id];
		var fundo = mini ? '<img src="' + mini + '" alt="">' : '<span style="color:#6E6478">' + IC.peca + "</span>";
		if (v && v.estado == "pronto" && v.url)
			return '<video src="' + E(v.url) + '" controls playsinline preload="metadata"' + (mini ? ' poster="' + mini + '"' : "") + "></video>";
		if (v && v.estado == "montando")
			return '<div class="vazio-v">' + fundo + "<b>" + (ui.aba == "estudio" ? "Montando o vídeo do estúdio" : "Juntando as fotos da câmera") + '</b><div class="barra-p"><i style="width:' + Math.max(4, Math.round(v.progresso || 0)) + '%"></i></div><span>' +
				(v.progresso ? Math.round(v.progresso) + "% pronto. " : "") + "Fica pronto sozinho; você pode sair desta tela.</span></div>";
		if (v && v.estado == "expirou")
			return '<div class="vazio-v">' + fundo + "<b>O vídeo expirou</b><span>Os vídeos ficam guardados por 24 horas. A ficha desta impressão continua aqui para sempre.</span></div>";
		if (v && v.estado == "sem_camera")
			return '<div class="vazio-v">' + fundo + "<b>Esta impressora não tem câmera</b><span>O vídeo do estúdio continua disponível: ele é montado pelo fatiamento, sem precisar de câmera.</span></div>";
		return '<div class="vazio-v">' + fundo + "<b>" + (emAndamento(t) ? "A peça está sendo impressa" : "Sem vídeo desta impressão") + "</b><span>" +
			(ui.aba == "estudio" ? "O vídeo do estúdio mostra a peça nascendo camada por camada, no cenário com a sua logo." : "O vídeo da câmera junta as fotos tiradas durante a impressão.") + "</span></div>";
	}

	function prazo(v) {
		if (!v || v.estado != "pronto" || !v.expira_em) return "";
		var d = data(v.expira_em); if (!d) return "";
		return '<span class="mi-prazo"><span>Vídeo disponível até</span> <span>' + E(/^(Hoje|Ontem|Amanhã)$/.test(diaCurto(d)) ? diaCurto(d).toLowerCase() : diaCurto(d)) + "</span> <span translate=\"no\">" + E(hora(d)) + "</span></span>";
	}

	function ficha(t) {
		var d = detalhe(t), fs = filamentos(t), ini = data(t.criado_em), fimD = data(t.terminado_em), tempo = tempoDe(t), custo = custoDe(t), g = gramasDe(t), m = metrosDe(t);
		var v = video(t, ui.aba);
		var periodo = ini ? "<span>" + E(mesmoDia(ini, new Date()) || mesmoDia(ini, new Date(Date.now() - 864e5)) ? diaCurto(ini) : ini.toLocaleDateString(Filuna.local(), { day: "2-digit", month: "long" })) +
			'</span> <span translate="no">' + E(hora(ini) + (fimD ? "–" + hora(fimD) : "")) + "</span>" : "";
		var bobs = (t.bobinas || []).filter(function (b) { return b && b.id; });
		var baixa = emAndamento(t) ? ["Na hora que terminar", "a Filuna tira das bobinas"] : bobs.length ? ["Feita", bobs.length + (bobs.length == 1 ? " bobina" : " bobinas") + " atualizada" + (bobs.length == 1 ? "" : "s")] : ["Sem bobina ligada", "ligue as bobinas no Estoque"];
		var h = '<div class="mi-ficha"><div class="mi-cab"><div>' +
			'<div class="mi-vabas"><button data-va="estudio" data-ajuda="espaco.impressoes.video_estudio" class="' + (ui.aba == "estudio" ? "on" : "") + '">Estúdio</button><button data-va="camera" data-ajuda="espaco.impressoes.video_camera" class="' + (ui.aba == "camera" ? "on" : "") + '">Câmera</button></div>' +
			'<div class="mi-video">' + areaVideo(t) + "</div>" +
			'<div class="mi-vrod">' + (prazo(v) || '<span class="s" style="font-size:12px;color:var(--muted)">' + (ui.aba == "estudio" ? "A peça nascendo, camada por camada" : "Fotos da câmera da impressora") + "</span>") +
			'<span style="display:flex;gap:6px"><button class="btn peq" id="miBaixar" data-ajuda="espaco.impressoes.baixar_video"' + (v && v.estado == "pronto" && v.url ? "" : " disabled") + ">" + IC.baixar + " Baixar</button>" +
			'<button class="btn peq" id="miPostar" data-ajuda="espaco.impressoes.postar"' + (v && v.estado == "pronto" && v.url ? "" : " disabled") + ">" + IC.postar + " Postar</button></span></div></div>" +
			"<div>" + '<div class="mi-nome"' + (t.produto ? ' translate="no"' : "") + ">" + E(t.produto || "Peça sem nome") + "</div>" +
			'<div class="mi-sub">' + periodo + (t.impressora ? ' · <span translate="no">' + E(t.impressora) + "</span>" : "") + " · <span>" + E(textoEstado(t)) + "</span></div>" +
			'<div class="mi-num">' +
			"<div><span>Tempo de impressão</span><b>" + (tempo != null ? tempoLongo(tempo) : "—") + "</b><small>" + (t.tempo_real_s != null ? "medido na impressora" : "previsto pelo fatiamento") + "</small></div>" +
			"<div><span>Filamento gasto</span><b>" + Filuna.gramas(g) + (m ? " · " + decimal(m, 1) + " m" : "") + "</b><small>" + (t.estimado ? "estimado" : emAndamento(t) ? "previsto pelo fatiamento" : "o que saiu das bobinas") + "</small></div>" +
			"<div><span>Custo da peça</span><b>" + (custo != null ? Filuna.dinheiro(custo) : "—") + "</b><small>" + (custo != null ? "só o filamento" : "sem preço de filamento") + "</small></div>" +
			"<div><span>Baixa no estoque</span><b>" + E(baixa[0]) + "</b><small>" + E(baixa[1]) + "</small></div></div>" +
			'<div class="mi-acoes"><button class="btn primario" id="miReimprimir" data-ajuda="espaco.impressoes.reimprimir">' + IC.reimprimir + " Reimprimir no fatiador</button>" +
			'<button class="btn mi-ml" id="miVender" data-ajuda="espaco.impressoes.vender">' + IC.vender + " Vender no Mercado Livre</button></div>" +
			'<div id="miAviso" class="s" style="margin-top:8px;font-size:12.5px;color:var(--ink2)"></div>';
		// filamentos
		h += '<div class="mi-dentro"><h4>Filamento usado</h4>' + (fs.length ? fs.map(function (f, i) {
			var b = bobinaDe(t, i), tipo = (b && b.tipo) || {}, nome = b ? [tipo.marca, tipo.material, tipo.cor_nome].filter(Boolean).join(" ") : (f.material || "Filamento") + " (cor do projeto)";
			return '<div class="mi-fil">' + Filuna.bobinaSVG(corDe(f, b), 38) + '<div style="min-width:0"><div class="t">' + E(nome || "Filamento") + (b ? Filuna.seloValidado(tipo.validado) : "") + "</div>" +
				'<div class="s">' + (b && b.codigo ? "Bobina " + E(b.codigo) + " · " : "") + 'Perfil de filamento: ' + E(f.preset || "—") + "</div></div>" +
				'<div class="v"><b>' + Filuna.gramas(f.gramas) + (f.metros ? " · " + decimal(f.metros, 1) + " m" : "") + "</b><span>" + (f.custo_centavos != null ? Filuna.dinheiro(f.custo_centavos / 100) + (f.custo_de == "perfil" ? " pelo perfil" : "") : "sem preço") + "</span></div></div>";
		}).join("") : '<div class="s" style="color:var(--ink2)">Esta impressão é de antes da ficha completa: o Filuna guardou só o peso total (' + Filuna.gramas(g) + ").</div>") + "</div>";
		// perfis
		var p = d.perfis || {};
		h += '<div class="mi-dentro"><h4>Perfis salvos desta impressão</h4><div class="mi-perf">' +
			"<div><span>Impressora</span><b>" + E(p.impressora || t.impressora || "—") + "</b></div>" +
			"<div><span>Perfil de fatiamento</span><b>" + E(p.processo || "—") + (d.altura_camada ? " · <span>camada " + decimal(d.altura_camada, 2) + " mm</span>" : "") + "</b></div>" +
			"<div><span>Arquivo do projeto</span><b>" + (t.arquivo ? (t.arquivo.situacao == "aqui" ? E(t.arquivo.nome) : t.arquivo.situacao == "ausente" ? "Não encontrado neste computador" : "Em outro computador") : "Não guardado") + "</b></div></div></div></div></div>";
		// linha do tempo
		h += '<div class="mi-sec"><h4>Do envio ao fim</h4><div class="mi-linha"><div class="p"><i></i><b>Enviada</b>' + (ini ? E(hora(ini)) : "") + '</div><div class="tr"></div>' +
			'<div class="p' + (emAndamento(t) ? " cinza" : "") + '"><i></i><b>' + (emAndamento(t) ? "Imprimindo" : t.estado == "concluido" ? "Terminou" : t.estado == "cancelado" ? "Cancelada" : "Parou") + "</b>" + (fimD ? E(hora(fimD)) : "") + '</div><div class="tr" style="' + (emAndamento(t) ? "opacity:.25" : "") + '"></div>' +
			'<div class="p' + (emAndamento(t) ? " cinza" : "") + '"><i></i><b>Estoque</b>' + (emAndamento(t) ? "depois do fim" : bobs.length ? "baixa feita" : "sem bobina") + "</div></div></div>";
		h += '<div class="mi-nota">Os vídeos ficam guardados por 24 horas. A ficha da impressão, com os perfis e o filamento, fica aqui para sempre.</div></div>';
		return h;
	}

	function desenharLista() {
		var visto = ui.vistoAntes, l = filtradas();
		document.getElementById("miLista").innerHTML = l.length ? l.map(function (t) { return itemLista(t, visto); }).join("") : '<div class="s" style="color:var(--muted);padding:14px">Nada com esse filtro.</div>';
		document.querySelectorAll("#miLista [data-mi]").forEach(function (b) { b.onclick = function () { ui.sel = b.dataset.mi; desenharTudo(); }; });
		l.forEach(function (t) { miniatura(t); });
	}

	function desenharFicha() {
		var t = ui.lista.filter(function (x) { return x.id == ui.sel; })[0], alvo = document.getElementById("miFicha");
		if (!t) { alvo.innerHTML = ""; return; }
		alvo.innerHTML = ficha(t);
		miniatura(t);
		var vid = alvo.querySelector("video");
		// antes do play, o quadro mostra a peça já pronta no cenário (não o começo, com a mesa vazia)
		var capa = function () { if (vid.paused && vid.currentTime == 0 && vid.duration > 1) vid.currentTime = vid.duration * 0.62; };
		if (vid) { if (vid.readyState >= 1) capa(); else vid.addEventListener("loadedmetadata", capa); }
		alvo.querySelectorAll("[data-va]").forEach(function (b) { b.onclick = function () { ui.aba = b.dataset.va; desenharFicha(); }; });
		var aviso = function (txt, ruim) { var a = document.getElementById("miAviso"); a.textContent = txt; a.style.color = ruim ? "var(--warn)" : "var(--ink2)"; };
		// 2.5.116: sem o arquivo neste computador, abre a cópia guardada no cofre do Filuna (servidor)
		var doCofre = function (senao) {
			aviso("Buscando o projeto guardado na sua conta…");
			return Filuna.nativo("impressoes.do_cofre", { trabalho: t.id }).then(function (r) {
				if (r && r.aberto) { aviso("Abrindo no fatiador…"); return Filuna.nativo("aba.abrir", { aba: "prepare" }); }
				return senao();
			}, function () { return senao(); });
		};
		document.getElementById("miReimprimir").onclick = function () {
			if (!t.arquivo || !t.produto_id)
				return doCofre(function () { aviso("O Filuna não guardou o arquivo desta impressão. Abra o projeto pela aba Projetos.", true); });
			if (t.arquivo.situacao != "aqui") {
				aviso("Procurando o arquivo…");
				return Filuna.nativo("arquivo.localizar", { produto_id: t.produto_id }).then(function (r) { if (r && r.aberto) Filuna.nativo("aba.abrir", { aba: "prepare" }); else aviso("Escolha onde está o arquivo para reimprimir.", true); }, function (e) { aviso(e.erro || e.message, true); });
			}
			aviso("Abrindo no fatiador…");
			Filuna.nativo("arquivo.abrir", { produto_id: t.produto_id }).then(function (r) {
				if (r && r.aberto === false) { t.arquivo.situacao = "ausente"; return aviso("Não achei o arquivo neste computador. Clique de novo para localizar.", true); }
				Filuna.nativo("aba.abrir", { aba: "prepare" });
			}, function (e) { aviso(e.erro || e.message, true); });
		};
		document.getElementById("miVender").onclick = function () {
			if (!Filuna.temToken()) return aviso("Entre na sua conta Filuna para vender.", true);
			location.href = "projeto.html#impressao=" + encodeURIComponent(t.id);
		};
		var v = video(t, ui.aba);
		var bx = document.getElementById("miBaixar"); if (bx && v && v.url) bx.onclick = function () { Filuna.abrirLink(v.url); };
		var po = document.getElementById("miPostar"); if (po) po.onclick = function () {
			if (SECOES.some(function (x) { return x[0] == "posts"; })) abrirSecao("posts");
			else aviso("Para postar, ligue o Post nas redes sociais no seu plano (Negócio › Minha marca).", true);
		};
	}

	function desenharTudo() {
		document.querySelectorAll(".mi-chips button").forEach(function (b) { b.classList.toggle("on", b.dataset.f == ui.filtro); });
		desenharLista();
		desenharFicha();
	}

	window.minhasImpressoes = function () {
		el().innerHTML = CSS + '<div class="mi-topo"><div>' + titulo("Meu espaço", "Minhas impressões", "Tudo o que você imprimiu pelo Filuna, com o vídeo, o filamento e os perfis de cada peça.") + "</div></div>" +
			'<div id="miCorpo" class="carregando" style="margin-top:18px">Carregando…</div>';
		ui.vistoAntes = lerVisto();
		Promise.all([Filuna.nativo("impressoes.listar", { limite: 200 }),
			Filuna.temToken() ? Filuna.api("GET", "/timelapses").catch(function () { return {}; }) : Promise.resolve({})]).then(function (r) {
			if (!document.getElementById("miCorpo")) return;   // o cliente já foi para outra tela
			ui.lista = r[0].impressoes || [];
			ui.videos = {};
			((r[1] || {}).timelapses || []).forEach(function (v) { if (v && v.trabalho_id) ui.videos[v.trabalho_id] = v; });
			if (!ui.lista.length) {
				document.getElementById("miCorpo").outerHTML = '<div class="mi-vazio" style="margin-top:18px"><div class="h1">Sua primeira impressão aparece aqui</div><p class="sub" style="margin:10px auto 18px;max-width:520px">' +
					"Mande uma peça para a impressora pelo Filuna. Quando ela terminar, esta tela mostra o tempo, o filamento, o custo, os perfis e o vídeo da peça.</p>" +
					'<button class="btn primario" id="miPreparar" data-ajuda="espaco.impressoes.preparar">Preparar uma impressão</button></div>';
				document.getElementById("miPreparar").onclick = function () { Filuna.nativo("aba.abrir", { aba: "prepare" }); };
				return;
			}
			if (!ui.sel || !ui.lista.some(function (t) { return t.id == ui.sel; })) ui.sel = ui.lista[0].id;
			var cont = { todas: ui.lista.length, terminadas: 0, andamento: 0, paradas: 0 };
			ui.lista.forEach(function (t) { cont[grupoEstado(t)]++; });
			document.getElementById("miCorpo").outerHTML = resumoMes() +
				'<div class="mi-barra"><div class="mi-chips">' + [["todas", "Todas"], ["terminadas", "Terminadas"], ["andamento", "Imprimindo"], ["paradas", "Paradas"]].map(function (f) {
					return '<button data-f="' + f[0] + '" data-ajuda="espaco.impressoes.filtro">' + E(f[1]) + "<em>" + cont[f[0]] + "</em></button>";
				}).join("") + '</div><input id="miBusca" type="search" placeholder="' + E(Filuna.t("Procurar peça ou impressora")) + '" data-ajuda="espaco.impressoes.busca" value="' + E(ui.busca) + '"></div>' +
				'<div class="mi"><div class="mi-lista" id="miLista"></div><div id="miFicha"></div></div>';
			document.querySelectorAll(".mi-chips button").forEach(function (b) { b.onclick = function () { ui.filtro = b.dataset.f; desenharTudo(); }; });
			document.getElementById("miBusca").oninput = function () { ui.busca = this.value; desenharLista(); };
			desenharTudo();
			var maisNova = ui.lista.reduce(function (a, t) { return t.criado_em > a ? t.criado_em : a; }, "");
			if (maisNova) marcarVisto(maisNova);
			st.impNovas = 0; menu();
		}, function (e) { if (document.getElementById("miCorpo")) document.getElementById("miCorpo").outerHTML = '<div class="erro" style="margin-top:18px">' + E(e.erro || e.message) + "</div>"; });
	};

	// Quantas impressões novas desde a última visita (o número rosa no menu).
	window.contarImpressoesNovas = function () {
		var visto = lerVisto();
		return Filuna.nativo("impressoes.listar", { limite: 50 }).then(function (r) {
			var l = r.impressoes || [];
			if (!visto) return l.length ? Math.min(l.length, 9) : 0;
			return l.filter(function (t) { return t.criado_em > visto; }).length;
		}, function () { return 0; });
	};
})();
