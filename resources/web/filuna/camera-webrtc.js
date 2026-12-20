/* Filuna — câmera WebRTC das impressoras Creality (K2, K1C novo, Hi).
 *
 * Essas impressoras só entregam o vídeo por WebRTC (H.264). Quem sabe receber WebRTC é o navegador embutido, então
 * esta página (o rodapé, sempre aberto) recebe o vídeo e entrega cada quadro, ainda codificado, ao repasse local do
 * programa. O repasse distribui como FLV para a tela Dispositivos, o site e o app, igual às outras câmeras.
 *
 * - A câmera só abre quando alguém quer ver: o programa avisa "camera.webrtc.pedir" (dev_id). Esta página não abre
 *   nada sozinha e não tenta de novo por conta própria: quem pede outra vez é o programa.
 * - "camera.webrtc.parar": ninguém mais está vendo, fecha tudo. "camera.webrtc.chave": pede um quadro-chave.
 * - A conversa com a impressora (oferta e resposta) passa pelo programa: Filuna.nativo("camera.webrtc.negociar").
 * - Os quadros saem por um Worker (RTCRtpScriptTransform), que abre ele mesmo a ligação com o repasse; em navegador
 *   sem esse recurso, a própria página faz o mesmo trabalho (createEncodedStreams).
 * - Uma sessão por impressora, no máximo.
 *
 *   FilunaCamWebrtc.estado() -> contadores para diagnóstico (sem o segredo do repasse) */
(function () {
	if (window.FilunaCamWebrtc || !window.Filuna || !Filuna.ouvir) return;
	var NEGOCIANDO_MS = 15000, SEM_QUADRO_MS = 8000, QUEDA_MS = 5000, CANDIDATOS_MS = 3000;
	var info = null, modo = "", prova = null, urlWorker = "", sessoes = {};
	var n = { pedidos: 0, iniciadas: 0, negociadas: 0, fechadas: 0, erros: 0, chaves_pedidas: 0 }, ultimoErro = "";

	// Envio dos quadros ao repasse. Roda dentro do Worker (ou na página, na reserva). O Worker é criado do texto
	// desta função, por isso ela não usa nada de fora dela.
	function criarEnvio(url, avisar) {
		var TETO = 2 * 1024 * 1024; // fila da ligação e tamanho de um quadro
		var ws = null, fechado = false, descartando = false, pedirChave = null, ultimoAviso = 0, ultimoPedido = 0, tConta = 0;
		var c = { quadros: 0, chaves: 0, bytes: 0, descartados: 0 };
		// o quadro tem imagem inteira (NAL 5)? Olha só até a primeira fatia de imagem
		function temIdr(b) {
			for (var i = 0, fim = b.length - 3; i < fim; i++) {
				if (b[i] || b[i + 1] || b[i + 2] != 1) continue;
				var t = b[i + 3] & 31;
				if (t == 5) return true;
				if (t >= 1 && t <= 4) return false;
				i += 3;
			}
			return false;
		}
		// conta para a página, no máximo a cada 2 s (a última contagem sai mesmo se os quadros pararem)
		function contar() {
			var agora = Date.now();
			if (agora - ultimoAviso < 2000) {
				if (!tConta && !fechado) tConta = setTimeout(function () { tConta = 0; contar(); }, 2000 - (agora - ultimoAviso));
				return;
			}
			ultimoAviso = agora;
			avisar({ t: "conta", quadros: c.quadros, chaves: c.chaves, bytes: c.bytes, descartados: c.descartados });
		}
		function chave() {
			var agora = Date.now();
			if (!pedirChave || agora - ultimoPedido < 1000) return;
			ultimoPedido = agora;
			try { var p = pedirChave(); if (p && p.catch) p.catch(function () {}); } catch (e) {}
		}
		// um quadro codificado = uma mensagem; o quadro segue adiante para o navegador decodificar
		function transformar(quadro, controle) {
			try {
				var dados = quadro.data, tam = dados ? dados.byteLength : 0;
				if (tam && !fechado) {
					var aberto = !!ws && ws.readyState == 1;
					// fila cheia (ou ligação ainda abrindo): descarta até o próximo quadro-chave
					if (!aberto || ws.bufferedAmount > TETO || tam > TETO) descartando = true;
					else if (descartando) {
						if (quadro.type == "key" || temIdr(new Uint8Array(dados))) descartando = false;
						else chave();
					}
					if (descartando) c.descartados++;
					else {
						ws.send(dados);
						c.quadros++;
						c.bytes += tam;
						if (quadro.type == "key") c.chaves++;
					}
					contar();
				}
			} catch (e) {}
			controle.enqueue(quadro);
		}
		try {
			ws = new WebSocket(url);
			ws.binaryType = "arraybuffer";
			ws.onopen = function () { avisar({ t: "ws", aberto: true }); };
			ws.onerror = function () {};
			ws.onclose = function () { if (!fechado) avisar({ t: "ws", aberto: false }); };
		} catch (e) { avisar({ t: "ws", aberto: false }); }
		return {
			transformar: transformar,
			chave: chave,
			ligarChave: function (f) { pedirChave = f; },
			fechar: function () { fechado = true; clearTimeout(tConta); try { if (ws) ws.close(); } catch (e) {} }
		};
	}
	// corpo do Worker: recebe o fluxo de quadros do navegador e passa pelo envio acima
	function corpoWorker() {
		var envio = null;
		self.onrtctransform = function (ev) {
			var tr = ev.transformer;
			if (envio) envio.fechar();
			envio = criarEnvio(tr.options.url, function (m) { self.postMessage(m); });
			if (tr.sendKeyFrameRequest) envio.ligarChave(function () { return tr.sendKeyFrameRequest(); });
			tr.readable.pipeThrough(new TransformStream({ transform: envio.transformar })).pipeTo(tr.writable).catch(function () {});
		};
		self.onmessage = function (ev) {
			var m = ev.data || {};
			if (m.t == "chave") { if (envio) envio.chave(); }
			else if (m.t == "fechar") { if (envio) envio.fechar(); self.close(); }
		};
		self.postMessage({ t: "pronto" });
	}

	function reserva() { return window.RTCRtpReceiver && RTCRtpReceiver.prototype.createEncodedStreams ? "pagina" : ""; }
	// Uma vez por página: confere se o Worker criado de texto sobe neste navegador. Se não subir, vale a reserva.
	function provar() {
		if (prova) return prova;
		prova = new Promise(function (ok) {
			if (!window.RTCRtpScriptTransform || !window.Worker || !window.Blob || !window.URL) { ok(reserva()); return; }
			var w = null, t = 0, fim = function (m) {
				clearTimeout(t);
				try { w.terminate(); } catch (e) {}
				ok(m);
			};
			try {
				urlWorker = URL.createObjectURL(new Blob([criarEnvio.toString() + "\n(" + corpoWorker.toString() + ")();\n"], { type: "text/javascript" }));
				w = new Worker(urlWorker);
				w.onmessage = function () { fim("worker"); };
				w.onerror = function (ev) { if (ev && ev.preventDefault) ev.preventDefault(); fim(reserva()); };
				t = setTimeout(function () { fim(reserva()); }, 3000);
			} catch (e) { fim(reserva()); }
		}).then(function (m) { modo = m; });
		return prova;
	}
	// porta e segredo do repasse local (o segredo não sai deste computador e não aparece em estado())
	function lerInfo() {
		if (info) return Promise.resolve(info);
		return Filuna.nativo("camera.webrtc.info", {}).then(function (r) {
			if (!r || !r.porta || !r.k) throw new Error("O repasse da câmera não está ligado.");
			info = { porta: +r.porta, k: String(r.k) };
			return info;
		});
	}

	function recado(s, m) {
		if (!m || s.fechada) return;
		if (m.t == "ws") {
			s.ws = !!m.aberto;
			if (!m.aberto) fechar(s, "O repasse local fechou a entrada do vídeo.");
		} else if (m.t == "conta") {
			if (m.quadros != s.quadros) s.visto = Date.now();
			s.quadros = m.quadros; s.chaves = m.chaves; s.bytes = m.bytes; s.descartados = m.descartados;
		}
	}
	function esperarCandidatos(pc) {
		return new Promise(function (ok) {
			if (pc.iceGatheringState == "complete") { ok(); return; }
			var t = 0, ver = function () { if (pc.iceGatheringState == "complete") fim(); };
			var fim = function () { clearTimeout(t); pc.removeEventListener("icegatheringstatechange", ver); ok(); };
			pc.addEventListener("icegatheringstatechange", ver);
			t = setTimeout(fim, CANDIDATOS_MS);
		});
	}

	function abrir(s) {
		if (!window.RTCPeerConnection) throw new Error("Este navegador não tem WebRTC.");
		if (!modo) throw new Error("Este navegador não entrega os quadros do vídeo WebRTC.");
		var cap = window.RTCRtpReceiver && RTCRtpReceiver.getCapabilities ? RTCRtpReceiver.getCapabilities("video") : null;
		var h264 = ((cap && cap.codecs) || []).filter(function (c) { return /^video\/h264$/i.test(c.mimeType || ""); });
		if (!h264.length) throw new Error("Este navegador não tem H.264 para o vídeo WebRTC.");
		var url = "ws://127.0.0.1:" + info.porta + "/webrtc-in?d=" + encodeURIComponent(s.dev) + "&k=" + encodeURIComponent(info.k);
		var principal = modo == "worker";
		s.modo = modo;
		var pc = s.pc = new RTCPeerConnection({ iceServers: [], encodedInsertableStreams: !principal });
		var tr = pc.addTransceiver("video", { direction: "sendrecv" });
		if (principal) {
			s.worker = new Worker(urlWorker);
			s.worker.onmessage = function (ev) { recado(s, ev.data); };
			s.worker.onerror = function (ev) { if (ev && ev.preventDefault) ev.preventDefault(); fechar(s, "O envio dos quadros parou."); };
			tr.receiver.transform = new RTCRtpScriptTransform(s.worker, { url: url });
		} else {
			// reserva: os fluxos precisam ser pegos logo depois de criar o receptor
			var fluxos = tr.receiver.createEncodedStreams();
			s.envio = criarEnvio(url, function (m) { recado(s, m); });
			fluxos.readable.pipeThrough(new TransformStream({ transform: s.envio.transformar })).pipeTo(fluxos.writable).catch(function () {});
		}
		tr.setCodecPreferences(h264); // a impressora só fala H.264; a oferta não leva outro formato
		// vídeo escondido: mantém o decodificador do navegador ligado (é ele que pede quadro-chave quando há perda)
		s.caixa = document.createElement("div");
		s.caixa.style.cssText = "position:fixed;left:-10000px;top:0;width:2px;height:2px;overflow:hidden;opacity:0;pointer-events:none";
		s.video = document.createElement("video");
		s.video.muted = true; s.video.playsInline = true; s.video.autoplay = true;
		s.video.setAttribute("muted", ""); s.video.setAttribute("playsinline", "");
		s.video.srcObject = new MediaStream([tr.receiver.track]);
		s.caixa.appendChild(s.video);
		(document.body || document.documentElement).appendChild(s.caixa);
		var p = s.video.play(); if (p && p.catch) p.catch(function () {});
		pc.onconnectionstatechange = function () {
			var e = pc.connectionState;
			clearTimeout(s.tQueda); s.tQueda = 0;
			if (e == "failed" || e == "closed") fechar(s, "A ligação com a câmera caiu.");
			else if (e == "disconnected") s.tQueda = setTimeout(function () { if (pc.connectionState == "disconnected") fechar(s, "A ligação com a câmera caiu."); }, QUEDA_MS);
		};
		return pc.createOffer().then(function (o) { return pc.setLocalDescription(o); }).then(function () { return esperarCandidatos(pc); }).then(function () {
			if (s.fechada) return null;
			return Filuna.nativo("camera.webrtc.negociar", { dev_id: s.dev, sdp: pc.localDescription.sdp });
		}).then(function (r) {
			if (s.fechada) return;
			if (!r || r.erro || !r.sdp) throw new Error((r && r.erro) || "A impressora não respondeu ao pedido da câmera.");
			return pc.setRemoteDescription({ type: "answer", sdp: r.sdp }).then(function () { if (!s.fechada) { s.negociada = Date.now(); n.negociadas++; } });
		});
	}

	function iniciar(dev) {
		dev = String(dev || "");
		if (!dev || sessoes[dev]) return; // nunca mais de uma sessão por impressora
		var s = sessoes[dev] = { dev: dev, inicio: Date.now(), negociada: 0, visto: 0, ws: false, modo: "", quadros: 0, chaves: 0, bytes: 0, descartados: 0, fechada: false, tQueda: 0, pc: null, worker: null, envio: null, video: null, caixa: null };
		n.iniciadas++;
		Promise.all([lerInfo(), provar()]).then(function () { if (!s.fechada) return abrir(s); })
			.catch(function (e) { fechar(s, (e && e.message) || "A câmera não abriu."); });
	}
	// fecha tudo da sessão: ligação, Worker, entrada do repasse e vídeo escondido. Com motivo, conta como erro.
	function fechar(s, motivo) {
		if (!s || s.fechada) return;
		s.fechada = true;
		if (sessoes[s.dev] === s) delete sessoes[s.dev];
		clearTimeout(s.tQueda);
		n.fechadas++;
		if (motivo) {
			n.erros++; ultimoErro = String(motivo).slice(0, 200);
			// 2.5.118: avisa o Detetive do programa, que investiga por que a câmera não abriu. Não espera resposta e
			// não quebra em programa sem essa ação.
			try { Filuna.nativo("detetive.camera_falhou", { dev_id: s.dev, motivo: ultimoErro }).catch(function () {}); } catch (e) {}
		}
		try { if (s.pc) { s.pc.onconnectionstatechange = null; s.pc.close(); } } catch (e) {}
		try { if (s.envio) s.envio.fechar(); } catch (e) {}
		if (s.worker) {
			var w = s.worker;
			w.onmessage = w.onerror = null;
			try { w.postMessage({ t: "fechar" }); } catch (e) {}
			setTimeout(function () { try { w.terminate(); } catch (e) {} }, 500);
		}
		try { if (s.video) s.video.srcObject = null; if (s.caixa) s.caixa.remove(); } catch (e) {}
		s.pc = s.worker = s.envio = s.video = s.caixa = null;
	}
	// O programa pede de novo enquanto alguém espera a imagem. Sessão viva (negociando há pouco, ou mandando
	// quadros) fica como está; sessão parada é fechada e outra começa.
	function pedir(dev) {
		dev = String(dev || "");
		var s = sessoes[dev], agora = Date.now();
		n.pedidos++;
		if (s && (agora - s.inicio < NEGOCIANDO_MS || agora - s.visto < SEM_QUADRO_MS)) return;
		if (s) fechar(s, "A câmera parou de mandar imagem.");
		iniciar(dev);
	}
	function chave(dev) {
		var s = sessoes[String(dev || "")];
		if (!s) return;
		n.chaves_pedidas++;
		// na reserva não há como pedir: o decodificador do vídeo escondido pede sozinho quando perde quadro
		try { if (s.worker) s.worker.postMessage({ t: "chave" }); } catch (e) {}
	}

	function estado() {
		var agora = Date.now();
		return {
			modo: modo, repasse: !!info, porta: info ? info.porta : 0,
			pedidos: n.pedidos, iniciadas: n.iniciadas, negociadas: n.negociadas, fechadas: n.fechadas, erros: n.erros, chaves_pedidas: n.chaves_pedidas, ultimo_erro: ultimoErro,
			sessoes: Object.keys(sessoes).map(function (d) {
				var s = sessoes[d];
				return { dev_id: d, modo: s.modo, aberta_ha_s: Math.round((agora - s.inicio) / 1000), negociada: !!s.negociada, ligacao: s.pc ? s.pc.connectionState : "", entrada: s.ws,
					quadros: s.quadros, chaves: s.chaves, bytes: s.bytes, descartados: s.descartados, sem_quadro_s: s.visto ? Math.round((agora - s.visto) / 1000) : -1 };
			})
		};
	}

	Filuna.ouvir("camera.webrtc.pedir", function (d) { if (d && d.dev_id) pedir(d.dev_id); });
	Filuna.ouvir("camera.webrtc.parar", function (d) { if (d && d.dev_id) fechar(sessoes[String(d.dev_id)], ""); });
	Filuna.ouvir("camera.webrtc.chave", function (d) { if (d && d.dev_id) chave(d.dev_id); });
	// a página vai fechar ou recarregar (troca de tema): solta a impressora e o repasse
	window.addEventListener("pagehide", function () { Object.keys(sessoes).forEach(function (d) { fechar(sessoes[d], ""); }); });
	lerInfo().catch(function () {});

	window.FilunaCamWebrtc = { estado: estado };
})();
