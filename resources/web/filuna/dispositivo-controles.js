/* Filuna — regras puras do cartão da impressora (dispositivo.html), testadas em node: dispositivo-controles.test.js.
 * Plano FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md, etapas E0.5 e E1. Nada aqui fala com o programa nem desenha a tela.
 * - tem(v, ativa, k): o botão k existe nesta impressora (só na impressora ativa)?
 * - tocadorDaCamera(v, ativa, temMpegts) -> {flv, camVivo}: qual vídeo a tela toca (FLV pelo mpegts, ou imagem/MJPEG).
 * - textoDepoisDoControle(r): a frase que aparece depois de um controle (o erro da impressora ou "Comando enviado").
 * - NOMES e linhaNaoExiste(v) (E1, chave motor_unico): "Não existe nesta impressora: ..." com o que a marca não faz.
 *   O programa só manda controles_nao_existem com a chave ligada; sem o campo a linha fica vazia (igual à 2.5.119). */
(function (raiz) {
	var NOMES = {
		bico: "aquecer o bico", mesa: "aquecer a mesa", home: "zerar os eixos", mover: "mover os eixos", luz: "luz",
		ventilador: "ventilador da peça", ventilador_aux: "ventilador auxiliar", ventilador_caixa: "ventilador da câmara",
		velocidade: "velocidade", carregar: "carregar filamento", descarregar: "descarregar filamento",
	};
	function tem(v, ativa, k) { return ativa && (v.controles || []).indexOf(k) >= 0; }
	function tocadorDaCamera(v, ativa, temMpegts) {
		var camVivo = ativa && v.camera_url && !/\/flv(\?|$)/.test(v.camera_url) ? (v.camera_repasse || v.camera_url) : ""; // FLV (Anycubic) ainda sem tocador
		var flv = ativa && v.camera_flv && temMpegts ? v.camera_flv : "";
		return { flv: flv, camVivo: camVivo };
	}
	function textoDepoisDoControle(r) { return r && r.erro ? r.erro : "Comando enviado para a impressora."; }
	function linhaNaoExiste(v) {
		var l = (v && v.controles_nao_existem) || [];
		if (!l.length) return "";
		return "Não existe nesta impressora: " + l.map(function (k) { return NOMES[k] || k; }).join(", ") + ".";
	}
	var api = { NOMES: NOMES, tem: tem, tocadorDaCamera: tocadorDaCamera, textoDepoisDoControle: textoDepoisDoControle, linhaNaoExiste: linhaNaoExiste };
	raiz.DispositivoControles = api;
	if (typeof module == "object" && module.exports) module.exports = api;
})(typeof window != "undefined" ? window : this);
