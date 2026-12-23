/* Filuna — IA da câmera (update 2.5.107, item 7; chave do servidor "camera_ia"). Tudo roda neste computador.
 *
 * A vigia olha, a cada 10 s (o programa avisa com o evento "camera_ia.tique", que chega com a aba escondida também),
 * cada impressora que está imprimindo: pega um quadro da câmera da impressora (pelo repasse local) ou da webcam USB
 * escolhida, recorta a zona da mesa, reduz para 224x224 e manda para a página da IA (ia/vigia.html, num quadro
 * escondido em https://ia.filuna.local/). Quando a mesma falha aparece em quadros seguidos acima do limite da
 * sensibilidade, mostra o aviso com a foto e "Pausar", e o programa conta ao servidor só o tipo e a hora.
 *
 *   CameraIA.iniciar()        liga tudo se a chave estiver ligada (desligada: não mexe em nada da tela)
 *   CameraIA.ajustes(v)       janela de ajustes da IA para a impressora v (lista ao vivo do Dispositivo)
 *   CameraIA.link()           html do link "IA da câmera" (vazio com a chave desligada)
 *
 * Ajustes ficam neste PC (localStorage "fl.camia"). Respostas "Era falha"/"Não era falha" também (o programa guarda
 * em <dados>/filuna/camera-ia/retornos). Mandar foto ao servidor e para o treino vem desligado.
 *
 * 2.5.108 (beta para clientes, chave "camera_ia_beta"): a vigia só liga depois que o cliente lê o aviso de beta e
 * confirma ("Entendi, ativar a vigia beta"). Se a IA não abre, não carrega em 90 s ou o PC não dá conta (3 quadros
 * seguidos acima de 5 s ou sem resposta), a vigia para e a tela diz "A vigia não está ativa neste computador".
 * O servidor recebe só a contagem do beta (ativou, recusou, desativou, inativa, era/não era falha), sem foto. */
(function () {
	"use strict";
	var LADO = 224;
	var NOMES = {
		espaguete: "Espaguete (fio solto no ar)",
		peca_solta: "A peça descolou da mesa",
		bolha_bico: "Bolha de plástico no bico",
		empenamento: "Empenamento (canto levantando)"
	};
	var LIMIAR = { baixa: 0.9, media: 0.75, alta: 0.6 }, SEGUIDOS = { baixa: 3, media: 2, alta: 2 };
	var SILENCIO_MS = 10 * 60 * 1000; // depois de um aviso, a mesma falha na mesma impressora espera 10 min
	var LENTO_MS = 5000, LENTOS_MAX = 3, PARTIDA_MS = 90000; // PC que não dá conta / IA que não carrega
	var BETA_TEXTO = "A vigia com IA está em beta. Ela olha a câmera da sua impressora no seu próprio computador e avisa se vir espaguete ou peça solta. " +
		"A imagem não sai do seu PC. Como é beta, ela pode deixar de avisar ou avisar sem precisar. A pausa automática vem desligada; você liga se quiser.";
	var INATIVA = "A vigia não está ativa neste computador.";
	var st = { ligada: false, pronto: false, inativa: "", lentos: 0, iframe: null, janela: null, cabeca: null, estado: {}, ocupado: false, pedidos: {}, seq: 0, porDev: {}, aviso: null };

	function E(s) { return String(s == null ? "" : s).replace(/[&<>"']/g, function (c) { return { "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]; }); }
	function conf() {
		var c = {};
		try { c = JSON.parse(localStorage.getItem("fl.camia") || "{}") || {}; } catch (e) {}
		if (c.ligada == null) c.ligada = true;
		c.sensibilidade = LIMIAR[c.sensibilidade] ? c.sensibilidade : "media";
		c.aceite = !!c.aceite;
		c.enviar_foto = !!c.enviar_foto; c.enviar_treino = !!c.enviar_treino; c.pausa_auto = !!c.pausa_auto;
		c.webcams = c.webcams || {}; c.zonas = c.zonas || {}; c.desligadas = c.desligadas || {};
		return c;
	}
	function gravar(c) { try { localStorage.setItem("fl.camia", JSON.stringify(c)); } catch (e) {} informar(c); }
	// 2.5.109: o programa conta ao site se a vigia olha cada impressora (Admin › Impressoras dos clientes)
	function informar(c) {
		c = c || conf();
		if (window.Filuna && Filuna.nativo)
			Filuna.nativo("ia.vigia_conf", { aceite: !!c.aceite, geral: c.ligada !== false, pausa_auto: !!c.pausa_auto, desligadas: c.desligadas || {} }).catch(function () {});
	}

	// ---------- página da IA (quadro escondido) ----------
	function montarPagina() {
		return Filuna.nativo("ia.preparar").then(function (r) {
			if (!r || !r.ligada || !r.url) throw new Error("A página da IA não abriu neste computador.");
			var f = document.createElement("iframe");
			f.src = r.url; f.title = "IA da câmera"; f.setAttribute("aria-hidden", "true");
			f.style.cssText = "position:absolute;width:1px;height:1px;border:0;left:-10px;top:-10px;visibility:hidden";
			document.body.appendChild(f);
			st.iframe = f; st.origem = new URL(r.url).origin;
			return new Promise(function (ok) { f.addEventListener("load", function () { st.janela = f.contentWindow; ok(); }); });
		});
	}
	window.addEventListener("message", function (ev) {
		if (!st.janela || ev.source !== st.janela || ev.origin !== st.origem) return;
		var m = ev.data;
		if (!m || m.filunaIA !== 1) return;
		if (m.tipo == "pronto") {
			st.pronto = !!m.ok; st.erro = m.ok ? "" : m.erro;
			if (!m.ok && m.erro != "sem modelo") parar("A IA não conseguiu iniciar neste computador.");
			return;
		}
		var p = st.pedidos[m.id];
		if (!p) return;
		delete st.pedidos[m.id];
		if (m.tipo == "resultado") p.ok(m); else p.falha(new Error(m.erro || "falhou"));
	});
	function enviarModelo() {
		return Filuna.nativo("ia.modelo").then(function (cab) {
			st.cabeca = cab && cab.classes ? cab : null;
			if (st.janela) st.janela.postMessage({ filunaIA: 1, tipo: "modelo", cabeca: st.cabeca }, st.origem);
			// com o modelo na mão, a IA tem 90 s para ficar pronta; senão o cliente fica sabendo
			if (st.cabeca && !st.pronto) setTimeout(function () { if (!st.pronto && st.cabeca) parar("A IA não conseguiu iniciar neste computador."); }, PARTIDA_MS);
		});
	}
	function perguntar(rgba) {
		return new Promise(function (ok, falha) {
			var id = "q" + (++st.seq);
			st.pedidos[id] = { ok: ok, falha: falha };
			st.janela.postMessage({ filunaIA: 1, tipo: "quadro", id: id, rgba: rgba }, st.origem, [rgba]);
			setTimeout(function () { if (st.pedidos[id]) { delete st.pedidos[id]; falha(new Error("a IA demorou demais")); } }, 20000);
		});
	}

	// ---------- quadros ----------
	var webcamVivas = {}; // deviceId -> { video, stream }
	function quadroWebcam(id) {
		var w = webcamVivas[id];
		var abrir = w ? Promise.resolve(w) : navigator.mediaDevices.getUserMedia({ video: { deviceId: { exact: id }, width: { ideal: 1280 } }, audio: false }).then(function (s) {
			var v = document.createElement("video"); v.muted = true; v.playsInline = true; v.srcObject = s;
			return v.play().then(function () { webcamVivas[id] = { video: v, stream: s }; return webcamVivas[id]; });
		});
		return abrir.then(function (w2) {
			if (!w2.video.videoWidth) return null;   // a webcam ainda não mandou imagem
			var c = document.createElement("canvas"), esc = Math.min(1, 640 / w2.video.videoWidth);
			c.larguraReal = w2.video.videoWidth; c.alturaReal = w2.video.videoHeight;
			c.width = Math.round(w2.video.videoWidth * esc); c.height = Math.round(w2.video.videoHeight * esc);
			c.getContext("2d").drawImage(w2.video, 0, 0, c.width, c.height);
			return c;
		});
	}
	function fecharWebcams(menos) {
		Object.keys(webcamVivas).forEach(function (id) { if (!menos[id]) { try { webcamVivas[id].stream.getTracks().forEach(function (t) { t.stop(); }); } catch (e) {} delete webcamVivas[id]; } });
	}
	function quadro(v, c) {
		var cam = c.webcams[v.dev_id];
		if (cam) return quadroWebcam(cam);
		return new Promise(function (ok) { if (!window.CamCartoes || !CamCartoes.quadro) ok(null); else CamCartoes.quadro(v, ok); });
	}
	// zona sugerida pelo tamanho da mesa: largura 70% (80% em mesa acima de 300 mm), altura pela proporção da mesa
	// vista um pouco de cima (0,6), encostada embaixo da imagem
	function zonaSugerida(mesa, w, h) {
		var lf = (mesa && mesa.largura > 300) ? 0.8 : 0.7, prop = mesa && mesa.largura ? (mesa.profundidade || mesa.largura) / mesa.largura : 1;
		var zw = lf * w, zh = Math.min(0.85 * h, zw * prop * 0.6);
		return { x: (1 - lf) / 2, y: Math.max(0, (0.92 * h - zh) / h), w: lf, h: zh / h };
	}
	function recortar(canvas, z) {
		var r = document.createElement("canvas"); r.width = LADO; r.height = LADO;
		var sx = Math.round(z.x * canvas.width), sy = Math.round(z.y * canvas.height), sw = Math.max(8, Math.round(z.w * canvas.width)), sh = Math.max(8, Math.round(z.h * canvas.height));
		var x = r.getContext("2d"); x.drawImage(canvas, sx, sy, sw, sh, 0, 0, LADO, LADO);
		return x.getImageData(0, 0, LADO, LADO).data.buffer;
	}

	// ---------- vigia ----------
	function tique() {
		var c = conf();
		if (!st.ligada || !c.aceite || st.inativa || !st.pronto || !st.cabeca || !c.ligada || st.ocupado) return;
		st.ocupado = true;
		Filuna.nativo("dispositivos.estado").then(function (e) {
			var lista = (e.impressoras || []).filter(function (v) { return v.dev_id && v.ligada && v.estado == "imprimindo" && !c.desligadas[v.dev_id]; });
			var usadas = {};
			lista.forEach(function (v) { if (c.webcams[v.dev_id]) usadas[c.webcams[v.dev_id]] = 1; });
			fecharWebcams(usadas);
			return lista.reduce(function (p, v) { return p.then(function () { return olhar(v, c); }).catch(function () {}); }, Promise.resolve());
		}).catch(function () {}).then(function () { st.ocupado = false; });
	}
	function olhar(v, c) {
		var t0 = performance.now();
		return quadro(v, c).then(function (cv) {
			if (!cv) return;
			var z = c.zonas[v.dev_id] || zonaSugerida(st.mesa, cv.width, cv.height);
			var dados;
			try { dados = recortar(cv, z); } catch (e) { st.erroQuadro = "A imagem desta câmera não pode ser lida pela IA."; return; }
			return perguntar(dados).then(function (r) {
				st.ultimo = { ms: r.ms, total: Math.round(performance.now() - t0), em: Date.now() };
				lento(r.ms > LENTO_MS);
				decidir(v, c, r, cv);
			}, function (e) { if (/demorou/.test(e.message)) lento(true); throw e; });
		});
	}
	// 3 quadros seguidos lentos demais (ou sem resposta): este PC não dá conta, a vigia para e avisa
	function lento(sim) {
		st.lentos = sim ? st.lentos + 1 : 0;
		if (st.lentos >= LENTOS_MAX) parar("Este computador não deu conta de rodar a IA a tempo.");
	}
	function parar(motivo) {
		if (st.inativa) return;
		st.inativa = motivo || "A IA não conseguiu iniciar neste computador.";
		contar("inativa", st.inativa);
		if (conf().aceite) mostrarInativa();
		atualizarLink();
	}
	function contar(evento, detalhe) {
		try { Filuna.nativo("ia.contar", { evento: evento, detalhe: detalhe || "", modelo: st.cabeca ? st.cabeca.versao || "" : "" }).catch(function () {}); } catch (e) {}
	}
	function atualizarLink() {
		var a = document.getElementById("abrirCameraIA");
		if (!a) return;
		var n = document.createElement("span"); n.innerHTML = rotulo();
		if (n.firstChild) { n.firstChild.onclick = a.onclick; a.replaceWith(n.firstChild); }
	}
	function rotulo() {
		if (!st.ligada) return "";
		var parada = conf().aceite && st.inativa;
		return '<a data-ajuda="camera.ia_abrir" class="voltar" id="abrirCameraIA" title="' + (parada ? E(INATIVA + " " + st.inativa) : "A IA olha a câmera enquanto imprime e avisa se a impressão falhar") + '"' +
			(parada ? ' style="color:#C2185B"' : "") + ">" + (parada ? "IA da câmera: não está ativa" : "IA da câmera (beta)") + "</a>";
	}

	function decidir(v, c, r, cv) {
		var lim = (st.cabeca.limiares && st.cabeca.limiares[c.sensibilidade]) || LIMIAR[c.sensibilidade];
		var precisa = (st.cabeca.seguidos && st.cabeca.seguidos[c.sensibilidade]) || SEGUIDOS[c.sensibilidade];
		// modelo com o mesmo limite para as três: quem diferencia é quantas olhadas seguidas confirmam a falha
		var L = st.cabeca.limiares, G = st.cabeca.seguidos;
		if (L && L.alta === L.media && L.media === L.baixa && G && G.media <= G.alta) precisa = c.sensibilidade == "alta" ? G.alta : c.sensibilidade == "media" ? G.alta + 1 : Math.max(G.baixa, G.alta + 2);
		var melhor = 0, j;
		for (j = 1; j < r.classes.length; j++) if (r.chances[j] > r.chances[melhor]) melhor = j;
		var d = st.porDev[v.dev_id] || (st.porDev[v.dev_id] = { classe: "", n: 0, avisado: {} });
		var cls = r.classes[melhor], p = r.chances[melhor];
		if (melhor == 0 || p < lim || !NOMES[cls]) { d.classe = ""; d.n = 0; return; }
		d.n = d.classe == cls ? d.n + 1 : 1; d.classe = cls;
		if (d.n < precisa) return;
		if (d.avisado[cls] && Date.now() - d.avisado[cls] < SILENCIO_MS) return;
		d.avisado[cls] = Date.now(); d.n = 0;
		avisar(v, c, cls, p, cv);
	}
	function avisar(v, c, cls, p, cv) {
		var foto = "";
		try { foto = cv.toDataURL("image/jpeg", 0.8); } catch (e) {}
		var auto = st.estado.pausa_auto_disponivel && c.pausa_auto;
		var pausar = auto ? Filuna.nativo("dispositivos.comando", { dev_id: v.dev_id, cmd: "pausar" }).then(function () { return true; }, function () { return false; }) : Promise.resolve(false);
		pausar.then(function (pausou) {
			Filuna.nativo("ia.alerta", { tipo: cls, confianca: Math.round(p * 100) / 100, impressora_modelo: v.modelo_nome || v.modelo || "", foto: foto,
				enviar_foto: !!(st.estado.fotos_disponivel && c.enviar_foto), pausou: pausou, modelo: st.cabeca.versao || "" }).catch(function () {});
			mostrarAviso({ v: v, tipo: cls, conf: p, foto: foto, pausou: pausou });
		});
	}

	// ---------- aviso na tela ----------
	function estilo() {
		if (document.getElementById("camia-css")) return;
		var s = document.createElement("style"); s.id = "camia-css";
		s.textContent = ".camia-final{width:min(980px,94vw)}.cf-passos{font-size:12.5px;color:#9A948C;margin:6px 0 12px}.cf-passos .ok{color:#1f8f5f}" +
			".cf-grade{display:grid;grid-template-columns:minmax(0,1.2fr) minmax(260px,1fr);gap:18px}.cf-guia{border:2px dashed #7CF2B6!important;border-radius:10px}" +
			".cf-guia span{position:absolute;top:-22px;left:0;background:#1f8f5f;color:#fff;font-size:11.5px;font-weight:700;padding:2px 8px;border-radius:8px;white-space:nowrap}" +
			".cf-nota{border:1px solid #ECE8E2;border-radius:12px;padding:12px 14px;margin:10px 0}.cf-topo{display:flex;justify-content:space-between;align-items:baseline}.cf-topo span{font-size:20px;font-weight:800}" +
			".cf-barra{height:8px;border-radius:6px;background:#F3F0EC;margin:8px 0 10px;overflow:hidden}.cf-barra i{display:block;height:100%}" +
			".cf-it{display:flex;justify-content:space-between;font-size:13px;padding:5px 0;border-top:1px solid #F6F3EF}.cf-it span:last-child{font-weight:600}" +
			".cf-av{background:#FFF1D6;border-radius:10px;padding:10px 12px;font-size:12.8px;color:#7A5200;margin-top:10px}" +
			"@media(max-width:760px){.cf-grade{grid-template-columns:1fr}}" +
			".camia-aviso{position:fixed;right:20px;top:20px;width:360px;z-index:9999;background:#fff;border-radius:16px;box-shadow:0 12px 40px rgba(0,0,0,.25);overflow:hidden;border-top:6px solid #FF2E8A;font-size:14px}" +
			".camia-aviso img{display:block;width:100%;max-height:220px;object-fit:contain;background:#111}.camia-aviso .c{padding:14px 16px}.camia-aviso h3{margin:0 0 4px;font-size:16px}" +
			".camia-aviso .tipo{color:#C2185B;font-weight:600}.camia-aviso .linha{display:flex;gap:8px;flex-wrap:wrap;margin-top:12px}.camia-aviso .mudo{color:#777;font-size:12px;margin-top:8px}" +
			".camia-fundo{position:fixed;inset:0;background:rgba(20,10,30,.45);z-index:9998;display:flex;align-items:center;justify-content:center}" +
			".camia-jan{background:#fff;border-radius:18px;width:min(720px,94vw);max-height:92vh;overflow:auto;padding:22px 24px;box-shadow:0 16px 50px rgba(0,0,0,.3)}" +
			".camia-jan h2{margin:0 0 6px}.camia-jan .grupo{margin:16px 0;padding-top:12px;border-top:1px solid #eee}.camia-jan .chips{display:flex;gap:8px;margin-top:8px}" +
			".camia-jan .chip{border:1px solid #ddd;border-radius:999px;padding:6px 14px;cursor:pointer;background:#fff}.camia-jan .chip.on{background:#FF2E8A;color:#fff;border-color:#FF2E8A}" +
			".camia-jan label.sw{display:flex;gap:10px;align-items:flex-start;margin:8px 0;cursor:pointer}.camia-jan .ajuda{color:#666;font-size:13px}" +
			".camia-zona{position:relative;display:inline-block;max-width:100%;margin-top:8px;user-select:none}.camia-zona canvas{display:block;max-width:100%;max-height:300px;border-radius:10px;background:#111}" +
			".camia-zona .r{position:absolute;border:3px solid #FF6B1A;background:rgba(255,107,26,.12);cursor:move}.camia-zona .r i{position:absolute;right:-8px;bottom:-8px;width:16px;height:16px;background:#FF6B1A;border-radius:50%;cursor:nwse-resize}";
		document.head.appendChild(s);
	}
	function mostrarAviso(a) {
		estilo();
		if (st.aviso) st.aviso.remove();
		var d = document.createElement("div"); d.className = "camia-aviso"; d.setAttribute("role", "alertdialog");
		d.innerHTML = (a.foto ? '<img alt="Foto da câmera na hora do aviso" src="' + a.foto + '">' : "") + '<div class="c"><h3>Possível falha na ' + E(a.v.nome || "impressora") + "</h3>" +
			'<div class="tipo">' + E(NOMES[a.tipo] || a.tipo) + "</div>" +
			(a.pausou ? '<div class="mudo">O Filuna pausou a impressão sozinho, como você pediu nos ajustes.</div>' : "") +
			'<div class="linha">' + (a.pausou ? "" : '<button data-ajuda="camera.ia_pausar" class="btn primario peq" data-a="pausar">Pausar</button>') +
			'<button data-ajuda="camera.ia_era_falha" class="btn peq" data-a="falha">Era falha</button><button data-ajuda="camera.ia_nao_era_falha" class="btn peq" data-a="nao">Não era falha</button><button data-ajuda="geral.fechar" class="btn peq" data-a="fechar">Fechar</button></div>' +
			'<div class="mudo" data-msg></div></div>';
		document.body.appendChild(d); st.aviso = d;
		var msg = d.querySelector("[data-msg]");
		d.querySelectorAll("[data-a]").forEach(function (b) {
			b.onclick = function () {
				var c = conf(), acao = b.dataset.a;
				if (acao == "fechar") { d.remove(); st.aviso = null; return; }
				if (acao == "pausar") {
					b.disabled = true; msg.textContent = "Pausando…";
					Filuna.nativo("dispositivos.comando", { dev_id: a.v.dev_id, cmd: "pausar" }).then(function (r) { msg.textContent = r && r.erro ? r.erro : "Pedido de pausa enviado para a impressora."; },
						function (e) { b.disabled = false; msg.textContent = e.message; });
					return;
				}
				Filuna.nativo("ia.retorno", { tipo: a.tipo, resposta: acao == "falha" ? "falha" : "nao_falha", confianca: a.conf, foto: a.foto, modelo: st.cabeca ? st.cabeca.versao : "",
					enviar_treino: !!(st.estado.fotos_disponivel && c.enviar_treino) }).then(function () {
					msg.textContent = acao == "falha" ? "Obrigado. A resposta ficou guardada neste computador." : "Obrigado. Isso ajuda a IA a errar menos.";
					d.querySelectorAll('[data-a="falha"],[data-a="nao"]').forEach(function (x) { x.disabled = true; });
				}, function (e) { msg.textContent = e.message; });
			};
		});
	}

	function mostrarInativa() {
		estilo();
		if (st.avisoInativa) st.avisoInativa.remove();
		var d = document.createElement("div"); d.className = "camia-aviso"; d.setAttribute("role", "alert");
		d.innerHTML = '<div class="c"><h3>' + INATIVA + '</h3><div class="mudo" style="font-size:13px;color:#444">' + E(st.inativa) +
			" Suas impressões continuam normais, mas a IA não está olhando a câmera.</div>" +
			'<div class="linha"><button data-ajuda="geral.fechar" class="btn peq" data-a="fechar">Fechar</button></div></div>';
		d.querySelector("[data-a]").onclick = function () { d.remove(); st.avisoInativa = null; };
		document.body.appendChild(d); st.avisoInativa = d;
	}

	// ---------- aviso de beta (antes de ativar) ----------
	function aceitar(depois) {
		estilo();
		var fundo = document.createElement("div"); fundo.className = "camia-fundo";
		fundo.innerHTML = '<div class="camia-jan" role="dialog" aria-label="Vigia com IA (beta)"><h2>Vigia com IA (beta)</h2>' +
			'<p style="line-height:1.5">' + E(BETA_TEXTO) + "</p>" +
			'<div style="display:flex;justify-content:flex-end;gap:8px;margin-top:16px"><button data-ajuda="camera.ia_beta_agora_nao" class="btn" id="ia-nao">Agora não</button>' +
			'<button data-ajuda="camera.ia_beta_ativar" class="btn primario" id="ia-sim">Entendi, ativar a vigia beta</button></div></div>';
		document.body.appendChild(fundo);
		fundo.querySelector("#ia-nao").onclick = function () { contar("recusou"); fundo.remove(); };
		fundo.querySelector("#ia-sim").onclick = function () {
			var n = conf(); n.aceite = true; n.ligada = true; gravar(n);
			contar("ativou"); fundo.remove(); atualizarLink();
			if (depois) depois(); else if (st.inativa) mostrarInativa();
		};
	}

	// ---------- ajustes ----------
	function ajustes(v) {
		if (!st.ligada || !v) return;
		if (!conf().aceite) return aceitar(function () { ajustes(v); });
		estilo();
		var c = conf(), fundo = document.createElement("div"); fundo.className = "camia-fundo";
		var ligadaAqui = c.ligada && !c.desligadas[v.dev_id];
		var modelo = st.inativa ? "" : st.estado.modelo ? "Modelo " + E(st.estado.modelo.versao) + (st.pronto ? ", pronto." : ", carregando…") : "O modelo da IA ainda não chegou. A vigia começa sozinha quando ele chegar.";
		var ret = st.estado.retornos || {};
		fundo.innerHTML = '<div class="camia-jan" role="dialog" aria-label="IA da câmera"><h2>IA da câmera (beta)</h2>' +
			(st.inativa ? '<div style="background:#FDE7EF;border-left:5px solid #C2185B;border-radius:10px;padding:10px 14px;margin:8px 0"><b>' + INATIVA + "</b><br>" + E(st.inativa) + "</div>" : "") +
			'<div class="ajuda">Olha a câmera enquanto a ' + E(v.nome || "impressora") + " imprime e avisa se aparecer espaguete, peça solta, bolha no bico ou empenamento. Tudo roda neste computador; nenhuma foto sai daqui sem você ligar abaixo.</div>" +
			'<div class="grupo"><label class="sw"><input type="checkbox" id="ia-lig"' + (ligadaAqui ? " checked" : "") + "> <span><b>Vigiar esta impressora</b><br><span class=\"ajuda\">" + modelo + "</span></span></label></div>" +
			'<div class="grupo"><b>Sensibilidade</b><div class="ajuda">Alta avisa mais cedo e pode dar mais alarme falso. Baixa só avisa quando tem bastante certeza.</div><div class="chips">' +
			["baixa", "media", "alta"].map(function (s) { return '<span data-ajuda="camera.ia_sensibilidade" class="chip' + (c.sensibilidade == s ? " on" : "") + '" data-s="' + s + '">' + { baixa: "Baixa", media: "Média", alta: "Alta" }[s] + "</span>"; }).join("") + "</div></div>" +
			'<div class="grupo"><b>Câmera</b><div class="chips"><span data-ajuda="camera.ia_camera_impressora" class="chip' + (c.webcams[v.dev_id] ? "" : " on") + '" data-cam="">Câmera da impressora</span><span data-ajuda="camera.ia_webcam" class="chip' + (c.webcams[v.dev_id] ? " on" : "") + '" data-cam="usb">Webcam USB</span></div><select id="ia-usb" style="margin-top:8px;display:none"></select></div>' +
			'<div class="grupo"><b>Zona da mesa</b><div class="ajuda">A IA olha só dentro do quadro laranja. A sugestão vem do tamanho da mesa da impressora; arraste para ajustar.</div><div class="camia-zona" id="ia-zona"><canvas width="480" height="270"></canvas><div class="r"><i></i></div></div>' +
			'<div class="linha" style="display:flex;gap:8px;margin-top:8px"><button data-ajuda="camera.ia_zona_sugerida" class="btn peq" id="ia-sug">Usar a sugestão</button><button data-ajuda="camera.ia_atualizar_imagem" class="btn peq" id="ia-foto">Atualizar a imagem</button></div></div>' +
			(st.estado.pausa_auto_disponivel ? '<div class="grupo"><label class="sw"><input type="checkbox" id="ia-pausa"' + (c.pausa_auto ? " checked" : "") + '> <span><b>Pausar sozinho quando tiver certeza</b><br><span class="ajuda">Sem isso, o Filuna só avisa e você decide.</span></span></label></div>' : "") +
			(st.estado.fotos_disponivel ? '<div class="grupo"><label class="sw"><input type="checkbox" id="ia-foto-env"' + (c.enviar_foto ? " checked" : "") + '> <span><b>Mandar a foto junto com o aviso</b><br><span class="ajuda">Desligado: o servidor da Filuna recebe só o tipo da falha e a hora.</span></span></label>' +
				'<label class="sw"><input type="checkbox" id="ia-treino"' + (c.enviar_treino ? " checked" : "") + '> <span><b>Mandar minhas respostas com a foto para melhorar a IA</b><br><span class="ajuda">Quando você responde "Era falha" ou "Não era falha".</span></span></label></div>' : "") +
			'<div class="ajuda">Respostas guardadas neste computador: ' + (ret.era_falha || 0) + " era falha, " + (ret.nao_era_falha || 0) + " não era falha.</div>" +
			'<div style="display:flex;justify-content:space-between;align-items:center;gap:8px;margin-top:16px"><a data-ajuda="camera.ia_desativar" class="ajuda" id="ia-sair" style="cursor:pointer;text-decoration:underline">Desativar a vigia beta neste computador</a>' +
			'<span style="display:flex;gap:8px"><button data-ajuda="geral.cancelar" class="btn" id="ia-cancel">Cancelar</button><button data-ajuda="geral.salvar" class="btn primario" id="ia-ok">Salvar</button></span></div></div>';
		document.body.appendChild(fundo);
		var q = function (s) { return fundo.querySelector(s); };
		var sens = c.sensibilidade, usb = c.webcams[v.dev_id] || "", zona = c.zonas[v.dev_id] || null, cv = q("#ia-zona canvas"), ret_ = q("#ia-zona .r"), img = null;
		fundo.querySelectorAll("[data-s]").forEach(function (ch) { ch.onclick = function () { sens = ch.dataset.s; fundo.querySelectorAll("[data-s]").forEach(function (x) { x.classList.toggle("on", x == ch); }); }; });
		var sel = q("#ia-usb");
		function listarUsb() {
			sel.style.display = "";
			sel.innerHTML = "<option>Procurando webcams…</option>";
			navigator.mediaDevices.getUserMedia({ video: true, audio: false }).then(function (s) { s.getTracks().forEach(function (t) { t.stop(); }); return navigator.mediaDevices.enumerateDevices(); }).then(function (l) {
				var cams = l.filter(function (d) { return d.kind == "videoinput"; });
				if (!usb && cams.length) usb = cams[0].deviceId;
				sel.innerHTML = cams.length ? cams.map(function (d, i) { return '<option value="' + E(d.deviceId) + '"' + (d.deviceId == usb ? " selected" : "") + ">" + E(d.label || "Webcam " + (i + 1)) + "</option>"; }).join("") : "<option value=\"\">Nenhuma webcam encontrada</option>";
				foto();
			}, function () { sel.innerHTML = "<option value=\"\">O Windows não deixou usar a webcam</option>"; usb = ""; });
		}
		sel.onchange = function () { usb = sel.value; foto(); };
		fundo.querySelectorAll("[data-cam]").forEach(function (ch) {
			ch.onclick = function () {
				fundo.querySelectorAll("[data-cam]").forEach(function (x) { x.classList.toggle("on", x == ch); });
				if (ch.dataset.cam == "usb") listarUsb(); else { usb = ""; sel.style.display = "none"; foto(); }
			};
		});
		if (usb) listarUsb();
		function desenharZona() {
			var z = zona || zonaSugerida(st.mesa, cv.width, cv.height), W = cv.clientWidth || cv.width, H = cv.clientHeight || cv.height;
			ret_.style.left = z.x * W + "px"; ret_.style.top = z.y * H + "px"; ret_.style.width = z.w * W + "px"; ret_.style.height = z.h * H + "px";
		}
		function foto() {
			var cc = { webcams: {} }; cc.webcams[v.dev_id] = usb;
			quadro(v, cc).then(function (fr) {
				var x = cv.getContext("2d");
				if (fr) { img = fr; cv.width = fr.width; cv.height = fr.height; x.drawImage(fr, 0, 0); }
				else { x.fillStyle = "#222"; x.fillRect(0, 0, cv.width, cv.height); x.fillStyle = "#fff"; x.font = "16px sans-serif"; x.fillText("A câmera ainda não mostrou imagem.", 20, 40); }
				desenharZona();
			}, function () { desenharZona(); });
		}
		// arrastar e redimensionar a zona (em frações da imagem)
		var arr = null;
		ret_.addEventListener("pointerdown", function (e) {
			var z = zona || zonaSugerida(st.mesa, cv.width, cv.height);
			arr = { x: e.clientX, y: e.clientY, z: { x: z.x, y: z.y, w: z.w, h: z.h }, tam: e.target.tagName == "I" };
			ret_.setPointerCapture(e.pointerId); e.preventDefault();
		});
		ret_.addEventListener("pointermove", function (e) {
			if (!arr) return;
			var W = cv.clientWidth, H = cv.clientHeight, dx = (e.clientX - arr.x) / W, dy = (e.clientY - arr.y) / H, z = arr.z;
			zona = arr.tam ? { x: z.x, y: z.y, w: Math.min(1 - z.x, Math.max(0.1, z.w + dx)), h: Math.min(1 - z.y, Math.max(0.1, z.h + dy)) }
				: { x: Math.min(1 - z.w, Math.max(0, z.x + dx)), y: Math.min(1 - z.h, Math.max(0, z.y + dy)), w: z.w, h: z.h };
			desenharZona();
		});
		ret_.addEventListener("pointerup", function () { arr = null; });
		q("#ia-sug").onclick = function () { zona = null; desenharZona(); };
		q("#ia-foto").onclick = foto;
		q("#ia-cancel").onclick = function () {
			fundo.remove();
			var n = conf(), usadas = {}; if (n.ligada) Object.keys(n.webcams).forEach(function (d) { usadas[n.webcams[d]] = 1; });
			fecharWebcams(usadas);   // a webcam aberta só para ver aqui é desligada
		};
		q("#ia-sair").onclick = function () { var n = conf(); n.aceite = false; gravar(n); contar("desativou"); fundo.remove(); atualizarLink(); };
		q("#ia-ok").onclick = function () {
			var n = conf();
			if (q("#ia-lig").checked) { delete n.desligadas[v.dev_id]; n.ligada = true; } else n.desligadas[v.dev_id] = 1;
			n.sensibilidade = sens;
			if (usb) n.webcams[v.dev_id] = usb; else delete n.webcams[v.dev_id];
			if (zona) n.zonas[v.dev_id] = zona; else delete n.zonas[v.dev_id];
			if (q("#ia-pausa")) n.pausa_auto = q("#ia-pausa").checked;
			if (q("#ia-foto-env")) n.enviar_foto = q("#ia-foto-env").checked;
			if (q("#ia-treino")) n.enviar_treino = q("#ia-treino").checked;
			gravar(n); fundo.remove();
		};
		setTimeout(foto, 0);
	}

	// ---------- último passo do envio (2.5.110, item 5): ligar a vigia ----------
	// Depois que a impressão sai pelo Preparar ou pela Farm: imagem da câmera com a linha da mesa, confiança da vigia pela
	// resolução e pela luz, pausa sozinha e o aviso de beta. "Imprimir sem vigia" não muda nada.
	function confianca(fr) {
		if (!fr) return { nota: 0, res: "sem imagem", luz: "sem imagem", resOk: 0, luzOk: 0 };
		var w = fr.larguraReal || fr.width || 0, h = fr.alturaReal || fr.height || 0, resOk = w >= 1280 ? 2 : w >= 960 ? 1 : 0;
		var luzOk = 1, brilho = 0;
		try {
			var c = document.createElement("canvas"); c.width = 64; c.height = 36; var x = c.getContext("2d"); x.drawImage(fr, 0, 0, 64, 36);
			var d = x.getImageData(0, 0, 64, 36).data, soma = 0;
			for (var i = 0; i < d.length; i += 4) soma += 0.299 * d[i] + 0.587 * d[i + 1] + 0.114 * d[i + 2];
			brilho = soma / (d.length / 4); luzOk = brilho < 45 ? 0 : brilho < 85 ? 1 : brilho > 235 ? 1 : 2;
		} catch (e) {}
		var nota = Math.round(((resOk + luzOk) / 4) * 100);
		return { nota: nota, res: w + " × " + h + " · " + ["fraca", "média", "boa"][resOk], luz: ["escuro", "um pouco escura", "boa"][luzOk], resOk: resOk, luzOk: luzOk };
	}
	function passoFinal(v) {
		if (!v || !v.dev_id || document.querySelector(".camia-fundo")) return;
		estilo();
		var c = conf(), fundo = document.createElement("div"); fundo.className = "camia-fundo";
		if (!v.camera && !c.webcams[v.dev_id]) {
			fundo.innerHTML = '<div class="camia-jan" role="dialog"><h2>Esta impressora não tem câmera</h2><p>Sem câmera a vigia não pode ligar. A impressão continua normalmente.</p>' +
				'<div style="display:flex;justify-content:flex-end;margin-top:14px"><button data-ajuda="camera.sem_camera_ok" class="btn primario" id="ia-ok">Entendi</button></div></div>';
			document.body.appendChild(fundo); fundo.querySelector("#ia-ok").onclick = function () { fundo.remove(); };
			return;
		}
		fundo.innerHTML = '<div class="camia-jan camia-final" role="dialog" aria-label="Ligar a vigia"><h2>Ligar a vigia?</h2>' +
			'<div class="ajuda">' + E(v.nome || "Impressora") + (v.peca ? " — " + E(v.peca) : "") + '</div>' +
			'<div class="cf-passos"><span class="ok">✓ Arquivo enviado</span> · <span class="ok">✓ Impressora começou</span> · <b>3. Vigia</b></div>' +
			'<div class="cf-grade"><div><div class="camia-zona" id="cf-zona"><canvas width="480" height="270"></canvas><div class="r cf-guia"><span>A mesa inteira está no quadro</span></div></div>' +
			'<div class="ajuda">Enquadre a mesa inteira dentro da linha verde. A vigia só olha o que está dentro dela.</div></div>' +
			'<div><b style="font-size:16px">A vigia olha a impressão por você</b><div class="ajuda">Ela roda no seu computador e avisa se vir espaguete ou peça solta.</div>' +
			'<div class="cf-nota"><div class="cf-topo"><b>Confiança da vigia</b><span id="cf-valor">…</span></div><div class="cf-barra"><i id="cf-barra"></i></div>' +
			'<div class="cf-it"><span>Resolução da câmera</span><span id="cf-res">…</span></div><div class="cf-it"><span>Luz no ambiente</span><span id="cf-luz">…</span></div>' +
			'<a data-ajuda="camera.acender_luz" class="ajuda" id="cf-luzbt" style="cursor:pointer;color:#C2185B;font-weight:600">Acender a luz da impressora</a></div>' +
			'<label class="sw"><input type="checkbox" id="cf-pausa"' + (c.pausa_auto ? " checked" : "") + '> <span><b>Pausar sozinha</b> se tiver certeza de que a peça soltou ou virou espaguete</span></label>' +
			'<div class="cf-av"><b>Atenção:</b> a vigia está em beta. Ela pode não ver um problema ou avisar sem motivo. Não deixe a impressora sozinha por muito tempo.</div>' +
			'<div id="cf-baixa" class="ajuda" style="display:none;color:#C2185B">Com essa imagem a vigia pode errar muito. Acenda a luz ou aproxime a câmera. Dá para ligar mesmo assim.</div>' +
			'<div style="display:flex;gap:10px;margin-top:12px"><button data-ajuda="camera.imprimir_sem_vigia" class="btn" id="cf-nao" style="flex:1">Imprimir sem vigia</button><button data-ajuda="camera.ligar_vigia" class="btn primario" id="cf-sim" style="flex:1">Ligar a vigia</button></div>' +
			'<label class="ajuda" style="display:block;margin-top:8px"><input type="checkbox" id="cf-nunca"> Não perguntar de novo depois de cada envio</label></div></div></div>';
		document.body.appendChild(fundo);
		var q = function (sel) { return fundo.querySelector(sel); }, cv = q("#cf-zona canvas"), guia = q("#cf-zona .r");
		function pintar(fr) {
			var x = cv.getContext("2d");
			if (fr) { cv.width = fr.width; cv.height = fr.height; x.drawImage(fr, 0, 0); }
			var z = c.zonas[v.dev_id] || zonaSugerida(st.mesa, cv.width, cv.height), W = cv.clientWidth || cv.width, H = cv.clientHeight || cv.height;
			guia.style.left = z.x * W + "px"; guia.style.top = z.y * H + "px"; guia.style.width = z.w * W + "px"; guia.style.height = z.h * H + "px";
			var k = confianca(fr), cor = k.nota >= 70 ? "#1f8f5f" : k.nota >= 40 ? "#B76E00" : "#C2185B";
			q("#cf-valor").textContent = k.nota >= 70 ? "Boa" : k.nota >= 40 ? "Média" : "Baixa"; q("#cf-valor").style.color = cor;
			q("#cf-barra").style.width = Math.max(8, k.nota) + "%"; q("#cf-barra").style.background = cor;
			q("#cf-res").textContent = k.res; q("#cf-luz").textContent = k.luz; q("#cf-baixa").style.display = k.nota < 40 ? "" : "none";
		}
		quadro(v, { webcams: c.webcams }).then(pintar, function () { pintar(null); });
		q("#cf-luzbt").onclick = function () { Filuna.nativo("dispositivos.controle", { dev_id: v.dev_id, tipo: "luz", ligar: true }).catch(function () {}); setTimeout(function () { quadro(v, { webcams: c.webcams }).then(pintar, function () {}); }, 2500); };
		function fechar() { if (q("#cf-nunca").checked) { var n = conf(); n.nao_perguntar_envio = true; gravar(n); } fundo.remove(); }
		q("#cf-nao").onclick = function () { contar("passo_final_sem_vigia"); fechar(); };
		q("#cf-sim").onclick = function () {
			var ligar = function () { var n = conf(); delete n.desligadas[v.dev_id]; n.ligada = true; n.pausa_auto = q("#cf-pausa").checked; gravar(n); contar("passo_final_ligou"); fechar(); };
			if (!conf().aceite) { var n = conf(); n.aceite = true; gravar(n); }   // o aviso de beta está nesta tela
			ligar();
		};
	}
	function oferecerNoEnvio(v) {
		var c = conf();
		if (!v || c.nao_perguntar_envio || (c.aceite && c.ligada && !c.desligadas[v.dev_id])) return;   // já vigia ou o cliente não quer a pergunta
		passoFinal(v);
	}

	// ---------- partida ----------
	function iniciar() {
		if (st.ligada || st.iniciando || !window.Filuna || !Filuna.chave || !(Filuna.chave("camera_ia") || Filuna.chave("camera_ia_beta"))) return Promise.resolve(false);
		st.iniciando = true;
		return Filuna.nativo("ia.estado").then(function (e) {
			st.estado = e || {};
			if (!e || !e.ligada) return false;
			st.ligada = true;
			Filuna.nativo("ia.mesa").then(function (m) { st.mesa = m; }).catch(function () {});
			return montarPagina().then(enviarModelo).then(function () { return true; });
		}).catch(function (e) { st.erro = e.message; if (st.ligada) parar(e.message); return false; }).then(function (r) { st.iniciando = false; return r; });
	}
	if (window.Filuna && Filuna.ouvir) {
		Filuna.ouvir("camera_ia.tique", tique);
		Filuna.ouvir("camera_ia.modelo", function () { if (st.ligada) Filuna.nativo("ia.estado").then(function (e) { st.estado = e || st.estado; }).then(enviarModelo).catch(function () {}); });
		Filuna.ouvir("chaves", function () { iniciar(); }); // a chave pode ligar depois da tela abrir
		// 2.5.109: o suporte da Filuna ligou ou desligou a vigia de uma impressora pelo admin. Sem o aceite do cliente
		// a vigia não começa: a tela mostra o aviso de beta para ele decidir.
		Filuna.ouvir("camera_ia.remoto", function (d) {
			var n = conf(), ligar = false;
			Object.keys(d || {}).forEach(function (k) { if (d[k]) { delete n.desligadas[k]; n.ligada = true; ligar = true; } else n.desligadas[k] = 1; });
			gravar(n);
			if (ligar && !n.aceite && st.ligada && !document.querySelector(".camia-fundo")) aceitar();
		});
		setTimeout(informar, 1500);
	}
	window.CameraIA = {
		iniciar: iniciar,
		ajustes: ajustes,
		passoFinal: passoFinal,
		oferecerNoEnvio: oferecerNoEnvio,
		link: rotulo,
		_st: st, _parar: parar, _lento: lento, _aceitar: aceitar, _zonaSugerida: zonaSugerida, _decidir: decidir, _mostrarAviso: mostrarAviso
	};
})();
