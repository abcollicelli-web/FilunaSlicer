/* Filuna — regras puras do cartão da impressora (dispositivo.html), testadas em node: dispositivo-controles.test.js.
 * Plano FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md, etapas E0.5 e E1 e seção 13 (juntar a tela, 2.5.120). Nada aqui fala com o
 * programa nem desenha a tela.
 * - tem(v, ativa, k): o botão k existe nesta impressora (só na impressora ativa)?
 * - tocadorDaCamera(v, ativa, temMpegts) -> {flv, camVivo}: qual vídeo a tela toca (FLV pelo mpegts, ou imagem/MJPEG).
 *   Com camera_tipo (só com a chave motor_unico) o tipo verificado decide; sem o campo, a regra da 2.5.119.
 * - textoDepoisDoControle(r): a frase que aparece depois de um controle (o erro da impressora, "esperando" ou
 *   "Comando enviado").
 * - deveConsultar(r) / textoDoResultado(res): o pedido ficou esperando a impressora? a frase do resultado lido por
 *   "dispositivos.resultado" (nunca número de código).
 * - precisaConfirmar(tipo, valor) / perguntaConfirmacao(tipo, valor, nome): extrudar, recuar e aquecer a câmara só
 *   saem com o sim do cliente.
 * - passosMover(v): 1/10/50 mm; a Bambu com xyz_ctrl só anda 1 ou 10 mm (passos_mover do cartão).
 * - linhaSoImprimindo(v): "Só durante uma impressão: ..." com a lista nova (chave), salvo quando é só a velocidade.
 * - NOMES e linhaNaoExiste(v) (E1, chave motor_unico): "Não existe nesta impressora: ..." com o que a marca não faz.
 *   O programa só manda controles_nao_existem com a chave ligada; sem o campo a linha fica vazia (igual à 2.5.119). */
(function (raiz) {
	var NOMES = {
		bico: "aquecer o bico", mesa: "aquecer a mesa", home: "zerar os eixos", mover: "mover os eixos",
		extrudar: "extrudar filamento", recuar: "recuar filamento", luz: "luz",
		ventilador: "ventilador da peça", ventilador_aux: "ventilador auxiliar", ventilador_caixa: "ventilador da câmara",
		velocidade: "velocidade", carregar: "carregar filamento", descarregar: "descarregar filamento",
		camara: "aquecer a câmara",
	};
	var ESPERANDO = "Pedido enviado — esperando a impressora…";
	var TEXTOS = {
		esperando: ESPERANDO, feito: "Feito.", enviado: "Enviado. A impressora não confirma quando termina.",
		recusou: "A impressora recusou o comando. Olhe a tela dela para ver o motivo.",
		incerto: "A impressora respondeu, mas não disse se fez. Confira na tela dela.",
		sem_resposta: "A impressora não respondeu. Confira na tela dela.",
		sem_conexao: "A impressora não está conectada agora. Confira se ela está ligada e na rede.",
		nao_existe: "Este controle não existe nesta impressora.",
	};
	function tem(v, ativa, k) { return ativa && (v.controles || []).indexOf(k) >= 0; }
	function tocadorDaCamera(v, ativa, temMpegts) {
		var tipo = v && v.camera_tipo;
		if (ativa && (tipo == "flv")) return { flv: v.camera_flv && temMpegts ? v.camera_flv : "", camVivo: "" };
		if (ativa && (tipo == "mjpeg" || tipo == "jpeg")) return { flv: "", camVivo: v.camera_repasse || v.camera_url || "" };
		var camVivo = ativa && v.camera_url && !/\/flv(\?|$)/.test(v.camera_url) ? (v.camera_repasse || v.camera_url) : ""; // FLV (Anycubic) ainda sem tocador
		var flv = ativa && v.camera_flv && temMpegts ? v.camera_flv : "";
		return { flv: flv, camVivo: camVivo };
	}
	// tira número de código de uma frase ("(código 1009)", "(-7010)", "[código 0x0500400E]")
	function semCodigo(t) {
		return String(t || "")
			.replace(/\s*\((?:c[oó]digo|code|cod\.?)\s*[^)]*\)/gi, "")
			.replace(/\s*\[(?:c[oó]digo|code)[^\]]*\]/gi, "")
			.replace(/\s*\(\s*-?(?:0x)?[0-9a-fA-F]+\s*\)/g, "")
			.replace(/\s*(?:c[oó]digo|code)\s+-?(?:0x)?[0-9a-fA-F]+/gi, "")
			.replace(/\s+$/, "");
	}
	function deveConsultar(r) { return !!(r && r.esperando && r.pedido); }
	function textoDepoisDoControle(r) {
		if (deveConsultar(r)) return r.texto || ESPERANDO;
		if (r && r.erro) return r.erro;
		if (r && r.texto) return r.texto;
		return "Comando enviado para a impressora.";
	}
	function textoDoResultado(res) {
		if (!res) return TEXTOS.sem_resposta;
		if (res.texto) return semCodigo(res.texto);
		return TEXTOS[res.estado] || TEXTOS.sem_resposta;
	}
	function precisaConfirmar(tipo, valor) { return tipo == "extrudar" || tipo == "recuar" || (tipo == "camara" && +valor > 0); }
	// frases inteiras (com e sem o nome), para o dicionário de inglês e espanhol achar o padrão
	function perguntaConfirmacao(tipo, valor, nome) {
		var t = "";
		if (tipo == "extrudar" && nome) t = "Empurrar " + valor + " mm de filamento pelo bico na " + nome + "? O bico precisa estar quente. Clique de novo para confirmar.";
		else if (tipo == "extrudar") t = "Empurrar " + valor + " mm de filamento pelo bico? O bico precisa estar quente. Clique de novo para confirmar.";
		else if (tipo == "recuar" && nome) t = "Puxar " + valor + " mm de filamento de volta na " + nome + "? Clique de novo para confirmar.";
		else if (tipo == "recuar") t = "Puxar " + valor + " mm de filamento de volta? Clique de novo para confirmar.";
		else if (tipo == "camara" && nome) t = "Aquecer a câmara na " + nome + " a " + valor + " °C? Clique de novo para confirmar.";
		else if (tipo == "camara") t = "Aquecer a câmara a " + valor + " °C? Clique de novo para confirmar.";
		return t;
	}
	function passosMover(v) { return v && v.passos_mover && v.passos_mover.length ? v.passos_mover : [1, 10, 50]; }
	function linhaSoImprimindo(v) {
		var l = (v && v.controles_impressao) || [];
		// sem a chave (sem controles_nao_existem) ou só a velocidade: a tela mantém a frase da 2.5.119
		if (!l.length || !v.controles_nao_existem || (l.length == 1 && l[0] == "velocidade")) return "";
		var nomes = l.map(function (k) { return NOMES[k] || k; }).join(", ");
		return "Só durante uma impressão: " + nomes + ".";
	}
	function linhaNaoExiste(v) {
		var l = (v && v.controles_nao_existem) || [];
		if (!l.length) return "";
		return "Não existe nesta impressora: " + l.map(function (k) { return NOMES[k] || k; }).join(", ") + ".";
	}
	var api = {
		NOMES: NOMES, TEXTOS: TEXTOS, tem: tem, tocadorDaCamera: tocadorDaCamera, textoDepoisDoControle: textoDepoisDoControle,
		linhaNaoExiste: linhaNaoExiste, semCodigo: semCodigo, deveConsultar: deveConsultar, textoDoResultado: textoDoResultado,
		precisaConfirmar: precisaConfirmar, perguntaConfirmacao: perguntaConfirmacao, passosMover: passosMover,
		linhaSoImprimindo: linhaSoImprimindo,
	};
	raiz.DispositivoControles = api;
	if (typeof module == "object" && module.exports) module.exports = api;
})(typeof window != "undefined" ? window : this);
