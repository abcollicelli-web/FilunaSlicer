/* Verificação das impressoras ao abrir (17/12/2026, desenho aprovado). Mostra o resultado de
 * FilunaDispositivos::verificar_conexoes e as ações: atualizar endereço, digitar o código novo, procurar de novo,
 * cadastrar como impressora nova. Fora do Filuna (navegador) entra o modo demonstração, que não salva nada. */
(function () {
	"use strict";
	var TEXTOS = {
		pt: {
			titulo: "Conferi suas impressoras", resumo: "{n} impressora(s) · {a} precisa(m) de você", tudoCerto: "Tudo certo com as suas impressoras!",
			procurando: "Procurando suas impressoras na rede…", ok: "conectada", mudou: "mudou de endereço", codigo: "pede o código novo", semCodigo: "código perdido", sumiu: "não achei",
			tMudou: "Era {de}, agora está em {para}.", tMudouCerta: "É a mesma impressora: o número de série confere.",
			tMudouProvavel: "Parece ser ela (é a única desse tipo na rede que ainda não está cadastrada).",
			tSemCodigo: "O código de acesso desta impressora foi perdido. Na impressora: Configurações › Rede (WLAN), ligue o Modo LAN e o Modo desenvolvedor e digite aqui o Código de acesso.",
			tCodigo: "A impressora recusou o código de acesso. Ele muda quando a impressora é reiniciada ou usada no programa do fabricante. Veja o novo na tela da impressora (Configurações › Rede).",
			tSumiu: "Não achei esta impressora na rede. Confira se ela está ligada e no mesmo Wi-Fi do computador.",
			atualizar: "Atualizar endereço", agoraNao: "Agora não", salvar: "Salvar", placeholder: "Código novo",
			atualizado: "Pronto! Endereço atualizado.", codigoOk: "Pronto! Código salvo e impressora conectada.", erro: "Não deu certo: {e}",
			procurar: "Procurar de novo na rede", nova: "Cadastrar como impressora nova", fechar: "Fechar",
			demo: "Modo demonstração: a tela está aberta fora do Filuna e nada é salvo."
		},
		es: {
			titulo: "Revisé tus impresoras", resumo: "{n} impresora(s) · {a} necesita(n) tu atención", tudoCerto: "¡Todo bien con tus impresoras!",
			procurando: "Buscando tus impresoras en la red…", ok: "conectada", mudou: "cambió de dirección", codigo: "pide el código nuevo", semCodigo: "código perdido", sumiu: "no la encontré",
			tMudou: "Era {de}, ahora está en {para}.", tMudouCerta: "Es la misma impresora: el número de serie coincide.",
			tMudouProvavel: "Parece ser ella (es la única de ese tipo en la red que aún no está registrada).",
			tSemCodigo: "Se perdió el código de acceso de esta impresora. En la impresora: Ajustes › Red (WLAN), activa el Modo LAN y el Modo desarrollador y escribe aquí el Código de acceso.",
			tCodigo: "La impresora rechazó el código de acceso. Cambia cuando la impresora se reinicia o se usa en el programa del fabricante. Mira el nuevo en la pantalla de la impresora (Ajustes › Red).",
			tSumiu: "No encontré esta impresora en la red. Revisa que esté encendida y en el mismo Wi-Fi que la computadora.",
			atualizar: "Actualizar dirección", agoraNao: "Ahora no", salvar: "Guardar", placeholder: "Código nuevo",
			atualizado: "¡Listo! Dirección actualizada.", codigoOk: "¡Listo! Código guardado e impresora conectada.", erro: "No funcionó: {e}",
			procurar: "Buscar de nuevo en la red", nova: "Registrar como impresora nueva", fechar: "Cerrar",
			demo: "Modo demostración: la pantalla está abierta fuera de Filuna y no se guarda nada."
		},
		en: {
			titulo: "I checked your printers", resumo: "{n} printer(s) · {a} need(s) you", tudoCerto: "All good with your printers!",
			procurando: "Looking for your printers on the network…", ok: "connected", mudou: "changed address", codigo: "needs the new code", semCodigo: "code lost", sumiu: "not found",
			tMudou: "It was {de}, now it is at {para}.", tMudouCerta: "It is the same printer: the serial number matches.",
			tMudouProvavel: "It looks like this one (the only one of this kind on the network not registered yet).",
			tSemCodigo: "This printer's access code was lost. On the printer: Settings › Network (WLAN), turn on LAN Mode and Developer Mode and type the Access Code here.",
			tCodigo: "The printer refused the access code. It changes when the printer restarts or is used in the maker's app. See the new one on the printer screen (Settings › Network).",
			tSumiu: "I couldn't find this printer on the network. Check that it is on and on the same Wi-Fi as the computer.",
			atualizar: "Update address", agoraNao: "Not now", salvar: "Save", placeholder: "New code",
			atualizado: "Done! Address updated.", codigoOk: "Done! Code saved and printer connected.", erro: "That didn't work: {e}",
			procurar: "Search the network again", nova: "Add as a new printer", fechar: "Close",
			demo: "Demo mode: this screen is open outside Filuna and nothing is saved."
		}
	};
	var F = window.Filuna, demo = false;
	var lingua = (window.FILUNA_IDIOMA || (F && F.idioma && F.idioma()) || "pt").slice(0, 2);
	var T = TEXTOS[lingua] || TEXTOS.pt;
	var ocultos = {}, mensagens = {};
	function $(id) { return document.getElementById(id); }
	function esc(s) { return String(s == null ? "" : s).replace(/[&<>"']/g, function (c) { return { "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]; }); }
	function f(m, v) { return m.replace(/\{(\w+)\}/g, function (_, k) { return v[k] == null ? "" : v[k]; }); }
	function nativo(acao, dados) {
		if (demo || !F || !F.nativo) return Promise.reject(new Error("demo"));
		return F.nativo(acao, dados || {});
	}
	var dados = { impressoras: [], procurando: false };

	function desenhar() {
		var lista = (dados.impressoras || []).filter(function (i) { return !ocultos[i.dev_id]; });
		var atencao = lista.filter(function (i) { return i.estado != "ok"; }).length;
		$("titulo").textContent = T.titulo;
		$("resumo").textContent = dados.procurando ? T.procurando : (lista.length ? (atencao ? f(T.resumo, { n: lista.length, a: atencao }) : T.tudoCerto) : "");
		var h = "";
		lista.forEach(function (i) {
			var e = i.estado || "ok", id = esc(i.dev_id), m = mensagens[i.dev_id];
			var selo = e == "codigo" && i.sem_codigo ? T.semCodigo : (T[e] || e);
			h += '<section class="imp ' + esc(e) + '"><h2>' + esc(i.nome || i.dev_id) + ' <span class="selo">' + esc(selo) + "</span></h2>";
			if (e == "mudou") {
				h += "<p>" + esc(f(T.tMudou, { de: i.ip, para: i.novo_ip })) + " " + esc(i.provavel ? T.tMudouProvavel : T.tMudouCerta) + "</p>";
				h += '<div class="acoes"><button data-ajuda="verificacao.atualizar" class="principal" data-a="atualizar" data-id="' + id + '" data-ip="' + esc(i.novo_ip) + '">' + esc(T.atualizar) + '</button><button data-ajuda="verificacao.agora_nao" data-a="ocultar" data-id="' + id + '">' + esc(T.agoraNao) + "</button></div>";
			} else if (e == "codigo") {
				h += "<p>" + esc(i.sem_codigo ? T.tSemCodigo : T.tCodigo) + "</p>";
				h += '<div class="acoes"><input id="cod-' + id + '" placeholder="' + esc(T.placeholder) + '" autocomplete="off" maxlength="40"><button data-ajuda="verificacao.salvar_codigo" class="principal" data-a="codigo" data-id="' + id + '">' + esc(T.salvar) + "</button></div>";
			} else if (e == "sumiu") {
				h += "<p>" + esc(T.tSumiu) + "</p>";
			}
			if (m) h += '<p class="msg ' + (m.ok ? "ok" : "erro") + '">' + esc(m.texto) + "</p>";
			h += "</section>";
		});
		if (demo) h += '<p class="vazio">' + esc(T.demo) + "</p>";
		$("lista").innerHTML = h;
		$("procurar").textContent = T.procurar;
		$("nova").textContent = T.nova;
		$("fechar").textContent = T.fechar;
	}

	function resultado(r, ok, okTexto, id) {
		if (r && r.erro) mensagens[id] = { ok: false, texto: f(T.erro, { e: r.erro }) };
		else { mensagens[id] = { ok: true, texto: okTexto }; dados.impressoras.forEach(function (i) { if (i.dev_id == id) i.estado = "ok"; }); }
		desenhar();
	}

	$("lista").addEventListener("click", function (ev) {
		var b = ev.target.closest("button[data-a]");
		if (!b) return;
		var id = b.getAttribute("data-id"), a = b.getAttribute("data-a");
		if (a == "ocultar") { ocultos[id] = true; desenhar(); return; }
		b.disabled = true;
		if (a == "atualizar")
			nativo("verificacao.atualizar", { dev_id: id, ip: b.getAttribute("data-ip") })
				.then(function (r) { resultado(r, true, T.atualizado, id); }, function (e) { resultado({ erro: String(e && e.message || e) }, false, "", id); });
		if (a == "codigo") {
			var c = ($("cod-" + id) || {}).value || "";
			nativo("verificacao.codigo", { dev_id: id, codigo: c.trim() })
				.then(function (r) { resultado(r, true, T.codigoOk, id); }, function (e) { resultado({ erro: String(e && e.message || e) }, false, "", id); });
		}
	});
	$("procurar").addEventListener("click", function (ev) {
		ev.preventDefault();
		dados.procurando = true; mensagens = {}; desenhar();
		nativo("verificacao.procurar").catch(function () { dados.procurando = false; desenhar(); });
	});
	$("nova").addEventListener("click", function (ev) {
		ev.preventDefault();
		nativo("aba.abrir", { aba: "filuna.dispositivo", secao: "conectar" }).catch(function () {});
		nativo("verificacao.fechar").catch(function () {});
	});
	$("fechar").addEventListener("click", function () { nativo("verificacao.fechar").catch(function () { window.close(); }); });

	if (F && F.ouvir) F.ouvir("verificacao.resultado", function (r) { dados = r || dados; dados.procurando = false; desenhar(); });
	nativo("verificacao.dados").then(function (r) { dados = r || dados; desenhar(); }, function () {
		demo = true;
		dados = { impressoras: [
			{ dev_id: "A", nome: "Elegoo Centauri", estado: "ok", ip: "192.168.1.30" },
			{ dev_id: "B", nome: "Bambu P2S da oficina", estado: "mudou", ip: "192.168.1.40", novo_ip: "192.168.1.57" },
			{ dev_id: "C", nome: "Bambu A1", estado: "codigo", ip: "192.168.1.41" },
			{ dev_id: "D", nome: "Bambu A1 da loja", estado: "codigo", sem_codigo: true, ip: "192.168.1.6" }] };
		desenhar();
	});
	desenhar();
})();
