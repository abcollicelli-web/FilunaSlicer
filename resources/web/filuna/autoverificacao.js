/* Autoverificação da impressora (desenho aprovado 17/12/2026). A Filuna (11 anos, tom da Novelinha) fala cada passo
 * enquanto FilunaAutoverificacao.cpp testa: conexão, sensores, multicor, câmera, arquivo de teste, bico, mesa e salvar.
 * Automática: sem "avançar"; só "Parar o teste", que avisa que não é recomendado. Fora do Filuna (navegador) entra
 * o modo demonstração, que só anima a tela e não fala com impressora nenhuma. */
(function () {
	"use strict";
	var TEXTOS = {
		pt: {
			titulo: "Conferindo o seu ateliê", sub: "Não vou imprimir nada nem mover os eixos.",
			garantia: "Só lê, aquece um pouco e desliga.", parar: "Parar o teste", fechar: "Fechar",
			conf: "Não recomendamos parar agora: esta verificação ajuda o Filuna a funcionar certinho com a sua impressora. Quer parar mesmo?",
			confNao: "Continuar o teste", confSim: "Parar mesmo",
			nome: { conexao: "Conexão", sensores: "Sensores", multicor: "Cores", camera: "Câmera", arquivo: "Envio de arquivo", bico: "Bico (120 °C)", mesa: "Mesa (50 °C)", salvar: "Guardar na sua conta" },
			inicio: "Amiguinho, aguarde! Estou conferindo o seu ateliê. Não vou imprimir nada nem mover os eixos.",
			fazendo: {
				conexao: "Primeiro, vou ver se a sua impressora me escuta…",
				sensores: "Agora estou lendo os sensores dela…",
				multicor: "Deixa eu ver quantas cores ela usa…",
				camera: "Abrindo a sua câmera… A imagem fica só aqui no seu computador.",
				arquivo: "Vou mandar um arquivinho de teste, sem imprimir, e apagar logo depois…",
				bico: "Aquecendo o seu bico até 120 °C…",
				mesa: "Aquecendo a sua mesa até 50 °C…",
				salvar: "Guardando tudo o que funcionou na sua conta…"
			},
			ok: {
				conexao: "Ela me respondeu! Estamos conectadas.",
				sensores: "Li os sensores: tudo respondendo.",
				multicor: "Prontinho, já sei como ela trabalha com as cores.",
				camera: "Achei a câmera!",
				arquivo: "Arquivo enviado e apagado!",
				bico: "O bico esquentou direitinho e já desliguei.",
				mesa: "A cama está quentinha! Já desliguei.",
				salvar: "Guardei na sua conta. Se reinstalar o Filuna, volta tudo."
			},
			falha: "Isso não funcionou. Já anotei para a equipe técnica.",
			pulado: "Esse eu pulei nesta impressora.",
			fimOk: "Terminei! Seu ateliê está prontinho.",
			fimFalha: "Terminei, mas algo não funcionou. Já avisei a equipe técnica, que vai procurar a solução.",
			fimParado: "Parei o teste. Desliguei o bico e a mesa.",
			chamado: "Chamado aberto para a equipe técnica: nº {n}.",
			semConta: "Entre na sua conta Filuna para a equipe receber o resultado.",
			demo: "Modo demonstração: a tela está aberta fora do Filuna."
		},
		es: {
			titulo: "Revisando tu taller", sub: "No voy a imprimir nada ni mover los ejes.",
			garantia: "Solo lee, calienta un poco y apaga.", parar: "Detener la prueba", fechar: "Cerrar",
			conf: "No recomendamos detener ahora: esta revisión ayuda a que Filuna funcione bien con tu impresora. ¿Quieres detenerla?",
			confNao: "Seguir la prueba", confSim: "Detener",
			nome: { conexao: "Conexión", sensores: "Sensores", multicor: "Colores", camera: "Cámara", arquivo: "Envío de archivo", bico: "Boquilla (120 °C)", mesa: "Cama (50 °C)", salvar: "Guardar en tu cuenta" },
			inicio: "¡Amiguito, espera! Estoy revisando tu taller. No voy a imprimir nada ni mover los ejes.",
			fazendo: {
				conexao: "Primero, voy a ver si tu impresora me escucha…",
				sensores: "Ahora estoy leyendo sus sensores…",
				multicor: "Déjame ver cuántos colores usa…",
				camera: "Abriendo tu cámara… La imagen se queda solo en tu computadora.",
				arquivo: "Voy a mandar un archivito de prueba, sin imprimir, y borrarlo enseguida…",
				bico: "Calentando tu boquilla hasta 120 °C…",
				mesa: "Calentando tu cama hasta 50 °C…",
				salvar: "Guardando en tu cuenta todo lo que funcionó…"
			},
			ok: {
				conexao: "¡Me respondió! Estamos conectadas.",
				sensores: "Leí los sensores: todo responde.",
				multicor: "Listo, ya sé cómo trabaja con los colores.",
				camera: "¡Encontré la cámara!",
				arquivo: "¡Archivo enviado y borrado!",
				bico: "La boquilla calentó bien y ya la apagué.",
				mesa: "¡La cama está calentita! Ya la apagué.",
				salvar: "Lo guardé en tu cuenta. Si reinstalas Filuna, vuelve todo."
			},
			falha: "Esto no funcionó. Ya lo anoté para el equipo técnico.",
			pulado: "Este lo salté en esta impresora.",
			fimOk: "¡Terminé! Tu taller está listo.",
			fimFalha: "Terminé, pero algo no funcionó. Ya avisé al equipo técnico, que va a buscar la solución.",
			fimParado: "Detuve la prueba. Apagué la boquilla y la cama.",
			chamado: "Ticket abierto para el equipo técnico: n.º {n}.",
			semConta: "Inicia sesión en tu cuenta Filuna para que el equipo reciba el resultado.",
			demo: "Modo demostración: la pantalla está abierta fuera de Filuna."
		},
		en: {
			titulo: "Checking your workshop", sub: "I won't print anything or move the axes.",
			garantia: "It only reads, warms up a little and turns off.", parar: "Stop the test", fechar: "Close",
			conf: "We don't recommend stopping now: this check helps Filuna work right with your printer. Stop anyway?",
			confNao: "Keep testing", confSim: "Stop",
			nome: { conexao: "Connection", sensores: "Sensors", multicor: "Colors", camera: "Camera", arquivo: "File upload", bico: "Nozzle (120 °C)", mesa: "Bed (50 °C)", salvar: "Save to your account" },
			inicio: "Hang on, buddy! I'm checking your workshop. I won't print anything or move the axes.",
			fazendo: {
				conexao: "First, let me see if your printer can hear me…",
				sensores: "Now I'm reading its sensors…",
				multicor: "Let me see how many colors it uses…",
				camera: "Opening your camera… The picture stays only on your computer.",
				arquivo: "I'll send a tiny test file, without printing, and delete it right away…",
				bico: "Heating your nozzle to 120 °C…",
				mesa: "Heating your bed to 50 °C…",
				salvar: "Saving everything that worked to your account…"
			},
			ok: {
				conexao: "It answered me! We're connected.",
				sensores: "I read the sensors: all responding.",
				multicor: "Done, now I know how it works with colors.",
				camera: "Found the camera!",
				arquivo: "File sent and deleted!",
				bico: "The nozzle heated up nicely and I turned it off.",
				mesa: "The bed is nice and warm! I turned it off.",
				salvar: "Saved to your account. If you reinstall Filuna, it all comes back."
			},
			falha: "That didn't work. I've noted it for the tech team.",
			pulado: "I skipped this one on this printer.",
			fimOk: "All done! Your workshop is ready.",
			fimFalha: "All done, but something didn't work. I've told the tech team, who will look for the fix.",
			fimParado: "I stopped the test. The nozzle and bed are off.",
			chamado: "Ticket opened for the tech team: no. {n}.",
			semConta: "Sign in to your Filuna account so the team gets the result.",
			demo: "Demo mode: this screen is open outside Filuna."
		}
	};
	var F = window.Filuna;
	var lingua = (window.FILUNA_IDIOMA || (F && F.idioma && F.idioma()) || "pt").slice(0, 2);
	var T = TEXTOS[lingua] || TEXTOS.pt;
	var ICONE = { espera: "·", fazendo: "…", ok: "✓", atencao: "!", falha: "✕", pulado: "–", interrompido: "■" };
	var e = { passos: [] }, demo = false;
	function $(id) { return document.getElementById(id); }
	function esc(s) { return String(s == null ? "" : s).replace(/[&<>"']/g, function (c) { return { "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]; }); }

	function fala() {
		if (e.fim) {
			if (e.interrompida) return T.fimParado;
			return e.passos.some(function (p) { return p.estado == "falha"; }) ? T.fimFalha : T.fimOk;
		}
		var atual = e.passos.filter(function (p) { return p.id == e.atual; })[0];
		if (!atual) return T.inicio;
		if (atual.estado == "fazendo") return T.fazendo[atual.id] || T.inicio;
		if (atual.estado == "ok" || atual.estado == "atencao") {
			if (atual.id == "multicor" && atual.dados && atual.dados.posicoes > 1) return lingua == "es" ? "¡Guau, es multicolor!" : lingua == "en" ? "Wow, it's multicolor!" : "Uau, ela é multicolorida!";
			return T.ok[atual.id] || T.inicio;
		}
		if (atual.estado == "falha") return T.falha;
		return T.pulado;
	}

	function desenhar() {
		$("titulo").textContent = T.titulo;
		$("sub").textContent = (e.nome ? e.nome + (e.modelo ? " · " + e.modelo : "") + " — " : "") + T.sub;
		$("garantia").textContent = T.garantia;
		$("parar").textContent = T.parar;
		$("fechar").textContent = T.fechar;
		$("confTexto").textContent = T.conf;
		$("confNao").textContent = T.confNao;
		$("confSim").textContent = T.confSim;
		$("fala").textContent = fala();
		$("mascote").classList.toggle("falando", !e.fim);
		$("passos").innerHTML = (e.passos || []).map(function (p) {
			var est = p.estado || "espera";
			return '<li class="' + esc(est) + '"><span class="ic" aria-hidden="true">' + (ICONE[est] || "·") + "</span><div><b>" + esc(T.nome[p.id] || p.id) +
				"</b>" + (p.detalhe ? "<small>" + esc(p.detalhe) + "</small>" : "") + "</div></li>";
		}).join("");
		$("parar").hidden = !!e.fim;
		$("fechar").hidden = !e.fim;
		var site = e.site || {}, aviso = "";
		if (e.fim && site.chamado) aviso = T.chamado.replace("{n}", site.chamado);
		else if (e.fim && site.aviso == "sem conta") aviso = T.semConta;
		if (demo) aviso = T.demo;
		$("aviso").textContent = aviso;
	}

	function nativo(acao, dados) {
		if (demo || !F || !F.nativo) return Promise.reject(new Error("demo"));
		return F.nativo(acao, dados || {});
	}
	$("parar").addEventListener("click", function () { $("confirma").hidden = false; });
	$("confNao").addEventListener("click", function () { $("confirma").hidden = true; });
	$("confSim").addEventListener("click", function () { $("confirma").hidden = true; nativo("autoverificacao.parar").catch(function () {}); });
	$("fechar").addEventListener("click", function () { nativo("autoverificacao.fechar").catch(function () { window.close(); }); });

	if (F && F.ouvir) {
		F.ouvir("autoverificacao.estado", function (x) { if (x) { e = x; desenhar(); } });
		F.ouvir("autoverificacao.pedir_parada", function () { $("confirma").hidden = false; });
	}
	nativo("autoverificacao.dados").then(function (x) { if (x && x.passos) e = x; desenhar(); }, function () {
		// demonstração: anima os passos sem impressora
		demo = true;
		var ids = ["conexao", "sensores", "multicor", "camera", "arquivo", "bico", "mesa", "salvar"], i = 0;
		e = { nome: "Minha impressora", modelo: "", passos: ids.map(function (id) { return { id: id, estado: "espera" }; }) };
		(function proximo() {
			if (i > 0) e.passos[i - 1].estado = "ok";
			if (i >= ids.length) { e.fim = true; desenhar(); return; }
			e.passos[i].estado = "fazendo"; e.atual = ids[i]; i++; desenhar(); setTimeout(proximo, 1200);
		})();
	});
	desenhar();
})();
