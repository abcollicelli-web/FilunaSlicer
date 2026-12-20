// Filuna 2.5.118 — painel "Conexões desta impressora" (tela Dispositivo › impressora).
//
// DESLIGADO PARA O CLIENTE (decisão do dono, 20/12/2026: "Nada para o cliente"). O que o Detetive acha vai só para o
// sistema (admin do site e painel do notebook); o cliente recebe só os avisos na caixa de mensagens. Com
// MOSTRAR_AO_CLIENTE = false (logo abaixo) este arquivo não desenha nada, não pede "detetive.estado" e não ouve evento
// nenhum: Detetive.html(v) devolve "" sempre. Só Detetive.cameraFalhou continua valendo. O código do painel fica
// guardado para o dia em que o dono mandar mostrar de novo; o que vem abaixo descreve o painel LIGADO.
//
// Mostra, em palavras simples, o que o Detetive do Filuna descobriu: por onde vem o controle, a câmera e os arquivos,
// o que pede o código de acesso, os problemas achados e o que o Filuna fez. O Detetive só lê: não envia comando.
//
// - Lê Filuna.nativo("detetive.estado") e ouve o evento "detetive.estado":
//   {"ligado":bool,"fila":[dev_id...],"aviso":"frase ou vazio","impressoras":{"<dev_id>":{"mapa":{...},"feito":[ids],
//    "em":"<hora ou vazio>","investigando":bool,"aviso_camera":"texto ou vazio",
//    "problemas":[{"id","texto","o_que_fazer"}]}}}
// - Cada problema aparece com o texto e, logo abaixo, "O que fazer:". As duas frases vêm do programa (campo
//   "problemas" da impressora); se o programa não mandar "o_que_fazer", vale o par de frases desta tela (PROBLEMA).
// - "ligado" falso (Detetive desligado neste computador): o painel não aparece.
// - O estilo do painel (id "detCss") entra uma vez no <head> da página; o innerHTML do painel nunca leva <style>.
// - O mapa: {"v":1,"marca":"...","servicos":[{"servico","funcao","porta","aberta","precisa_codigo","sem_codigo_ok"}],
//   "rotas":{"controle","camera","arquivo"},"problemas":["<id>"...]}. Nesta tela não aparece porta nem endereço.
// - Botão "Investigar de novo" -> Filuna.nativo("detetive.investigar", {dev_id}); o resultado chega pelo evento.
// - Programa sem o Detetive (ação não existe): o painel simplesmente não aparece.
//
//   Detetive.html(v)                    -> "" enquanto MOSTRAR_AO_CLIENTE for false; ligado, o HTML do painel para a
//                                          impressora ao vivo "v" (vazio se não há dev_id)
//   Detetive.cameraFalhou(dev, motivo)  -> avisa o programa que a câmera não abriu (não espera resposta)
var Detetive = (function () {
	// Decisão do dono (20/12/2026): o bloco "Conexões desta impressora" NÃO aparece para o cliente. Com false, nada é
	// desenhado e nenhum trabalho é feito a cada atualização da tela. Só trocar para true com ordem do dono.
	var MOSTRAR_AO_CLIENTE = false;
	var E = Filuna.esc;
	// Estilo do painel: entra UMA vez no <head> (porEstilo). Nunca vai dentro do innerHTML do painel: era isso que
	// fazia o bloco piscar (uma atualização saía sem o estilo, a seguinte voltava com ele).
	var CSS = '.det{margin-top:18px;padding-top:14px;border-top:1px solid var(--line)}' +
		'.det-topo{display:flex;align-items:center;justify-content:space-between;gap:10px}' +
		'.det-sub{color:var(--ink2);font-size:13px;margin:6px 0 4px}' +
		'.det-rota{display:flex;justify-content:space-between;gap:12px;padding:8px 0;border-bottom:1px solid rgba(0,0,0,.06);font-size:13.5px}' +
		'.det-rota b{font-weight:600;white-space:nowrap}.det-rota span{color:var(--ink2);text-align:right}.det-rota span.falta{color:var(--muted)}' +
		'.det-h{font-size:12.5px;font-weight:700;color:var(--ink2);margin:14px 0 2px}' +
		'.det-serv{display:flex;justify-content:space-between;gap:12px;padding:6px 0;border-bottom:1px solid rgba(0,0,0,.06);font-size:13px}' +
		'.det-serv .n{font-weight:600}.det-serv .i{color:#8a817a;text-align:right}.det-serv .i .cod{color:var(--warn);font-weight:600}.det-serv .i .livre{color:var(--good);font-weight:600}' +
		'.det-prob{margin-top:8px;padding:10px 12px;border-radius:10px;background:var(--warn-bg);color:var(--warn);font-size:13.5px}' +
		'.det-ok{margin-top:8px;padding:10px 12px;border-radius:10px;background:var(--good-bg);color:var(--good);font-size:13.5px}' +
		'.det-nota{margin-top:8px;padding:10px 12px;border-radius:10px;background:var(--side);border:1px solid var(--line);color:var(--ink2);font-size:13.5px}' +
		'.det-fazer{margin-top:6px;color:var(--ink)}.det-fazer b{font-weight:700}' +
		'.det-como{display:inline-block;margin-top:10px;color:var(--muted);font-size:12.5px;text-decoration:underline;cursor:pointer}' +
		'.det-como-txt{margin:6px 0 0 18px;color:var(--ink2);font-size:13px}.det-como-txt li{margin:3px 0}' +
		'.det-feito{margin:4px 0 0 18px;color:var(--ink2);font-size:13px}.det-feito li{margin:3px 0}' +
		'.det-pe{margin-top:10px;color:var(--muted);font-size:12.5px}.det .spin{width:16px;height:16px;border-width:2px;margin-right:8px}';
	function porEstilo() {
		if (document.getElementById("detCss")) return;
		var s = document.createElement("style");
		s.id = "detCss";
		s.textContent = CSS;
		(document.head || document.documentElement).appendChild(s);
	}

	// nome de cada serviço em palavras de gente (ids estáveis da tabela do Detetive)
	var SERVICO = {
		"moonraker": "painel da impressora",
		"bambu-mqtt": "conexão direta da Bambu Lab",
		"creality-webrtc": "câmera por vídeo ao vivo",
		"mjpeg": "câmera por fotos em sequência",
		"rtsp": "câmera por vídeo da impressora",
		"ftps": "envio de arquivos protegido",
		"elegoo-cc2": "conexão direta da Elegoo",
		"elegoo-sdcp": "conexão direta da Elegoo (modelos anteriores)",
		"anycubic-lan": "conexão direta da Anycubic",
		"flashforge": "conexão direta da Flashforge",
		"prusalink": "painel da Prusa",
		"octoprint": "painel OctoPrint",
		"http": "página da impressora no navegador",
		"ssh": "acesso técnico do fabricante"
	};
	var SERVICO_OUTRO = "outro serviço da impressora";
	var FUNCAO = { controle: "para o controle", camera: "para a câmera", arquivo: "para os arquivos", painel: "para ver o painel" };
	// rotas: rótulo e o que dizer quando o Filuna não achou caminho
	var ROTAS = [["controle", "Controle", "caminho não encontrado"], ["camera", "Câmera", "câmera não encontrada"], ["arquivo", "Arquivos", "caminho não encontrado"]];
	// problemas: lista fechada do Detetive (id -> [o que é, o que fazer]). Vale quando o programa não manda as frases.
	var PROBLEMA = {
		camera_exige_senha_fabricante: ["A câmera desta impressora exige a senha de vídeo do fabricante. O Filuna ainda não abre essa câmera.",
			"Veja a câmera pelo aplicativo do fabricante. O controle e os arquivos continuam funcionando pelo Filuna."],
		camera_sem_resposta: ["A câmera da impressora não respondeu.",
			"Confira na tela da impressora se a câmera está ligada. Depois toque em Investigar de novo."],
		camera_precisa_codigo: ["Esta marca precisa do código de acesso para mostrar a câmera.",
			"Pegue o código de acesso na tela da impressora e conecte a impressora de novo com ele."],
		camera_nao_encontrada: ["O Filuna não achou câmera nesta impressora.",
			"Se a impressora tem câmera, confira na tela dela se a câmera está ligada. Depois toque em Investigar de novo."],
		controle_sem_resposta: ["A impressora não respondeu ao Filuna.",
			"Confira se ela está ligada e na mesma rede deste computador. Depois toque em Investigar de novo."],
		controle_precisa_codigo: ["A impressora respondeu, mas pede o código de acesso para conectar.",
			"Pegue o código de acesso na tela da impressora e conecte a impressora de novo com ele."],
		nenhum_servico: ["O Filuna não achou a impressora neste endereço. Ela pode estar desligada ou ter mudado de endereço.",
			"Confira se ela está ligada, na mesma rede deste computador e com o modo LAN ativo. Se o endereço mudou, conecte a impressora de novo."]
	};
	// "Como o Filuna investiga": explicação curta, aberta pelo link do próprio painel
	var COMO = [
		"O Filuna olha quais caminhos de rede a impressora oferece e qual deles responde para o controle, a câmera e os arquivos.",
		"Ele só lê: não envia comando para a impressora e não vê os seus arquivos.",
		"Com a impressora imprimindo, ele não testa nada.",
		"Você pode pedir de novo quando quiser, no botão Investigar."
	];
	// o que o Filuna fez (lista fechada)
	var FEITO = {
		mapa_gravado: "Guardou este mapa das conexões para as próximas vezes.",
		camera_registrada: "Achou a câmera e ligou a imagem no cartão da impressora.",
		aviso_cliente: "Avisou você sobre o que encontrou."
	};

	var est = null;          // última resposta de detetive.estado
	var semDetetive = false; // o programa não tem a ação: o painel não aparece
	var lendo = false;
	var pedido = {};         // dev_id -> { t: quando clicou, aceito: o programa já respondeu ao pedido }
	var msg = {};            // dev_id -> recado de erro do último pedido
	var como = {};           // dev_id -> a explicação "Como o Filuna investiga" está aberta
	var PEDIDO_MS = 90000;   // sem notícia do pedido depois disso: volta ao normal e lê de novo

	function nomeServico(id) { return SERVICO[String(id || "")] || SERVICO_OUTRO; }
	function da(dev) { return (est && est.impressoras && est.impressoras[dev]) || null; }
	function naFila(dev) { return !!(est && est.fila && est.fila.indexOf(dev) >= 0); }
	function investigando(dev) {
		var i = da(dev);
		return !!((i && i.investigando) || naFila(dev) || pedido[dev]);
	}

	function receber(e) {
		if (!e || typeof e != "object" || e.erro) return;
		est = { ligado: e.ligado !== false, aviso: String(e.aviso || ""), fila: Array.isArray(e.fila) ? e.fila.map(String) : [], impressoras: (e.impressoras && typeof e.impressoras == "object") ? e.impressoras : {} };
		semDetetive = false;
		// o pedido feito pelo botão acabou quando o programa já aceitou e a impressora saiu da fila
		Object.keys(pedido).forEach(function (dev) {
			var i = da(dev);
			if (pedido[dev].aceito && !naFila(dev) && !(i && i.investigando)) delete pedido[dev];
		});
		atualizar();
	}
	function ler() {
		if (lendo) return;
		lendo = true;
		var p;
		try { p = Filuna.nativo("detetive.estado", {}); } catch (e) { p = Promise.reject(e); }
		p.then(function (r) {
			lendo = false;
			if (r && r.erro) { if (!est) semDetetive = true; atualizar(); return; }
			receber(r);
		}, function () { lendo = false; if (!est) semDetetive = true; atualizar(); });
	}

	function investigar(dev) {
		if (!dev || investigando(dev)) return;
		var meu = pedido[dev] = { t: Date.now(), aceito: false };
		msg[dev] = "";
		atualizar();
		var falhou = function (texto) {
			if (pedido[dev] === meu) delete pedido[dev];
			msg[dev] = texto || "Não deu para investigar agora. Tente de novo daqui a pouco.";
			atualizar();
		};
		var p;
		try { p = Filuna.nativo("detetive.investigar", { dev_id: dev }); } catch (e) { p = Promise.reject(e); }
		p.then(function (r) {
			if (r && r.erro) { falhou(String(r.erro)); return; }
			meu.aceito = true;
			ler(); // o resultado chega pelo evento; a leitura cobre o caso de o evento ter passado antes
		}, function () { falhou(""); });
		setTimeout(function () {
			if (pedido[dev] !== meu) return;
			delete pedido[dev];
			ler();
			atualizar();
		}, PEDIDO_MS);
	}

	function rotaHtml(r, rotas) {
		var id = String((rotas && rotas[r[0]]) || "");
		return '<div class="det-rota"><b>' + r[1] + "</b>" + (id ? "<span>" + E(nomeServico(id)) + "</span>" : '<span class="falta">' + r[2] + "</span>") + "</div>";
	}
	function servicoHtml(s) {
		var codigo = s.precisa_codigo ? '<span class="cod">pede o código de acesso</span>' : s.sem_codigo_ok ? '<span class="livre">funciona sem código</span>' : "";
		var funcao = FUNCAO[String(s.funcao || "")] || "";
		return '<div class="det-serv"><span class="n">' + E(nomeServico(s.servico)) + '</span><span class="i">' + (funcao ? "<span>" + funcao + "</span>" : "") +
			(funcao && codigo ? " · " : "") + codigo + "</span></div>";
	}

	// Problemas a mostrar: [{id, texto, fazer}]. O programa manda "problemas":[{"id","texto","o_que_fazer"}] por impressora;
	// quando manda o par completo, vale o dele. Sem "o_que_fazer", vale o par desta tela (as duas frases juntas, para não
	// repetir a mesma orientação com palavras diferentes). Id desconhecido só aparece se o programa mandou o texto.
	function problemasDe(i, mapa) {
		var doPrograma = {}, ids = [];
		(Array.isArray(i.problemas) ? i.problemas : []).forEach(function (p) {
			var id = p && typeof p == "object" ? String(p.id || "") : "";
			if (!id || doPrograma[id]) return;
			doPrograma[id] = { texto: String(p.texto || ""), fazer: String(p.o_que_fazer || "") };
			ids.push(id);
		});
		(Array.isArray(mapa.problemas) ? mapa.problemas : []).forEach(function (id) {
			id = String(id || "");
			if (id && ids.indexOf(id) < 0) ids.push(id);
		});
		var lista = [];
		ids.forEach(function (id) {
			var p = doPrograma[id], local = PROBLEMA.hasOwnProperty(id) ? PROBLEMA[id] : null;
			if (p && p.texto && (p.fazer || !local)) lista.push({ id: id, texto: p.texto, fazer: p.fazer });
			else if (local) lista.push({ id: id, texto: local[0], fazer: local[1] });
		});
		return lista;
	}
	function comoHtml(dev) {
		var h = '<a href="#" class="det-como" data-det-como="' + E(dev) + '">Como o Filuna investiga</a>';
		if (como[dev]) h += '<ul class="det-como-txt">' + COMO.map(function (f) { return "<li>" + f + "</li>"; }).join("") + "</ul>";
		return h;
	}

	function miolo(dev) {
		var i = da(dev), mapa = i && i.mapa && typeof i.mapa == "object" && i.mapa.rotas ? i.mapa : null, agora = investigando(dev);
		var botao = function (rotulo) {
			return '<button data-ajuda="dispositivo.investigar_conexoes" class="btn peq" data-det-investigar="' + E(dev) + '"' + (agora ? " disabled" : "") + ">" + rotulo + "</button>";
		};
		var h = '<div class="det-topo"><div class="lbl">Conexões desta impressora</div>' + (agora ? "" : botao(mapa ? "Investigar de novo" : "Investigar")) + "</div>";
		if (agora) h += '<div class="det-nota"><span class="spin"></span><span>Investigando… pode levar alguns segundos.</span></div>';
		if (msg[dev]) h += '<div class="det-prob">' + E(msg[dev]) + "</div>";
		if (est.aviso && !agora) h += '<div class="det-nota">' + E(est.aviso) + "</div>"; // pedido que o programa não pôde atender agora
		if (!mapa) {
			if (!agora) h += '<div class="det-sub">Ainda não investigada. Toque em Investigar para o Filuna descobrir por onde esta impressora conversa com este computador. Ele só lê; não envia comando para a impressora.</div>';
			return h + comoHtml(dev);
		}
		h += '<div class="det-sub">Por onde o Filuna conversa com esta impressora. Esta parte só lê; não envia comando.</div>';
		h += ROTAS.map(function (r) { return rotaHtml(r, mapa.rotas); }).join("");
		var abertos = (Array.isArray(mapa.servicos) ? mapa.servicos : []).filter(function (s) { return s && s.aberta; });
		if (abertos.length) {
			h += '<div class="det-h">O que a impressora oferece pela rede</div>' + abertos.map(servicoHtml).join("");
			if (!abertos.some(function (s) { return s.precisa_codigo; })) h += '<div class="det-pe">Nada aqui pede o código de acesso.</div>';
		}
		var problemas = problemasDe(i, mapa);
		if (problemas.length) h += '<div class="det-h">Problemas encontrados</div>' + problemas.map(function (p) {
			return '<div class="det-prob"><div>' + E(p.texto) + "</div>" + (p.fazer ? '<div class="det-fazer"><b>O que fazer:</b> <span>' + E(p.fazer) + "</span></div>" : "") + "</div>";
		}).join("");
		else h += '<div class="det-ok">' + (mapa.rotas.controle && mapa.rotas.camera && mapa.rotas.arquivo ? "Tudo certo: controle, câmera e arquivos respondendo." : "Nenhum problema encontrado nas conexões.") + "</div>";
		// o motivo da câmera já aparece na lista de problemas; o recado só entra quando não há problema de câmera listado
		if (i.aviso_camera && !problemas.some(function (p) { return p.id.indexOf("camera_") == 0 || p.texto == i.aviso_camera; }))
			h += '<div class="det-nota"><b>Sobre a câmera:</b> <span>' + E(i.aviso_camera) + "</span></div>";
		var feito = (Array.isArray(i.feito) ? i.feito : []).filter(function (f) { return FEITO[f]; });
		if (feito.length) h += '<div class="det-h">O que o Filuna fez</div><ul class="det-feito">' + feito.map(function (f) { return "<li>" + FEITO[f] + "</li>"; }).join("") + "</ul>";
		if (i.em) h += '<div class="det-pe"><span>Última investigação:</span> <span>' + E(i.em) + "</span></div>";
		return h + comoHtml(dev);
	}

	// HTML do painel para a impressora ao vivo (v = cartão de dispositivos.estado). Só para impressora ligada a este
	// computador (com dev_id). Antes da primeira leitura o painel fica escondido e aparece quando o programa responde.
	function html(v) {
		if (!MOSTRAR_AO_CLIENTE) return ""; // decisão do dono (20/12/2026): nada para o cliente
		var dev = String((v && v.dev_id) || "");
		if (!dev || semDetetive || (est && !est.ligado)) return "";
		porEstilo();
		if (!est) { ler(); return '<div class="det" id="detPainel" data-dev="' + E(dev) + '" style="display:none"></div>'; }
		return '<div class="det" id="detPainel" data-dev="' + E(dev) + '">' + miolo(dev) + "</div>";
	}
	// redesenha só o painel, no lugar (não mexe no resto da tela nem reinicia a câmera)
	function atualizar() {
		var el = document.getElementById("detPainel");
		if (!el) return;
		if (semDetetive || !est || !est.ligado) { el.style.display = "none"; el.innerHTML = ""; return; }
		porEstilo();
		el.innerHTML = miolo(el.getAttribute("data-dev") || "");
		el.style.display = "";
	}

	// Câmera pedida e não abriu: avisa o programa (o Detetive investiga por que). Não espera resposta e não quebra em
	// programa sem a ação. No máximo um aviso por impressora a cada 30 s.
	var avisado = {};
	function cameraFalhou(dev, motivo) {
		dev = String(dev || "");
		var agora = Date.now();
		if (!dev || agora - (avisado[dev] || 0) < 30000) return;
		avisado[dev] = agora;
		try { Filuna.nativo("detetive.camera_falhou", { dev_id: dev, motivo: String(motivo || "").slice(0, 200) }).catch(function () {}); } catch (e) {}
	}

	// Painel desligado para o cliente: não ouve evento, não escuta clique e não pede o estado ao programa.
	if (MOSTRAR_AO_CLIENTE) {
		// o evento traz o estado inteiro; se vier só um aviso de mudança, lê de novo
		Filuna.ouvir("detetive.estado", function (e) { if (e && e.impressoras) receber(e); else ler(); });
		Filuna.ouvir("mostrar", ler);
		document.addEventListener("click", function (ev) {
			var b = ev.target && ev.target.closest ? ev.target.closest("[data-det-investigar]") : null;
			if (b && !b.disabled) { investigar(b.getAttribute("data-det-investigar")); return; }
			var c = ev.target && ev.target.closest ? ev.target.closest("[data-det-como]") : null;
			if (c) {
				if (ev.preventDefault) ev.preventDefault();
				var dev = c.getAttribute("data-det-como") || "";
				como[dev] = !como[dev];
				atualizar();
			}
		});
		ler();
	}

	return { html: html, cameraFalhou: cameraFalhou };
})();
