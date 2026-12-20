// Teste do painel "Conexões desta impressora" (detetive.js) fora do navegador, sem instalar nada:
//   node resources/web/filuna/detetive.test.js
// Usa um Filuna de mentira e um documento mínimo. Confere o desenho com o mapa de uma Creality K2, de uma impressora
// sem nada aberto, de uma impressora ainda não investigada e do estado "investigando"; o botão "Investigar de novo";
// o aviso de câmera que falhou; o programa sem o Detetive (o painel não aparece); "O que fazer" de cada problema (frases
// do programa ou desta tela, sem repetir); o link "Como o Filuna investiga"; o recado do programa; e o Detetive desligado.
//
// Decisão do dono (20/12/2026): o painel NÃO aparece para o cliente (MOSTRAR_AO_CLIENTE = false no detetive.js).
// - grupo 12: o arquivo como vai para o cliente (desligado) não desenha, não ouve evento e não chama o programa;
//   Detetive.cameraFalhou continua chamando.
// - grupos 1 a 11 e 13: o painel guardado, ligado só aqui no teste (pagina() troca a constante para true na cópia em
//   memória; o arquivo do cliente não muda). O grupo 13 confere o estilo uma vez no <head> e nada piscando.
"use strict";
const fs = require("fs");
const path = require("path");
const vm = require("vm");
const assert = require("assert");

const codigo = fs.readFileSync(path.join(__dirname, "detetive.js"), "utf8");
// o arquivo que vai para o cliente sai DESLIGADO; a cópia ligada existe só na memória deste teste
const CHAVE = "var MOSTRAR_AO_CLIENTE = false;";
assert.strictEqual(codigo.split(CHAVE).length, 2, "detetive.js tem de sair com MOSTRAR_AO_CLIENTE = false (decisão do dono, 20/12/2026)");
assert(!/MOSTRAR_AO_CLIENTE\s*=\s*true/.test(codigo), "ninguém liga o painel dentro do arquivo");
const codigoLigado = codigo.replace(CHAVE, "var MOSTRAR_AO_CLIENTE = true;");
const espera = () => new Promise((ok) => setImmediate(ok));
let feitos = 0;
// os objetos vêm de outro contexto (vm): compara pelo conteúdo
function igual(a, b, nome) { assert.strictEqual(JSON.stringify(a), JSON.stringify(b), nome); }
function ok(nome) { feitos++; console.log("ok: " + nome); }

// mapas de exemplo, no formato do desenho (CORRECOES v2)
const K2 = { v: 1, marca: "creality", servicos: [
	{ servico: "moonraker", funcao: "controle", porta: 7125, aberta: true, precisa_codigo: false, sem_codigo_ok: true },
	{ servico: "creality-webrtc", funcao: "camera", porta: 8000, aberta: true, precisa_codigo: false, sem_codigo_ok: true },
	{ servico: "mjpeg", funcao: "camera", porta: 8080, aberta: false, precisa_codigo: false, sem_codigo_ok: false },
	{ servico: "http", funcao: "painel", porta: 80, aberta: true, precisa_codigo: false, sem_codigo_ok: false }],
	rotas: { controle: "moonraker", camera: "creality-webrtc", arquivo: "moonraker" }, problemas: [] };
const VAZIA = { v: 1, marca: "desconhecida", servicos: [], rotas: { controle: "", camera: "", arquivo: "" }, problemas: ["nenhum_servico"] };
const BAMBU = { v: 1, marca: "bambu", servicos: [
	{ servico: "bambu-mqtt", funcao: "controle", porta: 8883, aberta: true, precisa_codigo: true, sem_codigo_ok: false },
	{ servico: "servico-que-nao-existe", funcao: "outra", porta: 1, aberta: true, precisa_codigo: false, sem_codigo_ok: false }],
	rotas: { controle: "bambu-mqtt", camera: "", arquivo: "" }, problemas: ["camera_precisa_codigo", "id_que_nao_existe", "<b>x</b>"] };

// Monta uma página de mentira. "responder" decide o que o programa devolve em cada ação.
// comoCliente = true: roda o arquivo como ele vai para o cliente (painel desligado); sem isso, o painel ligado em teste.
function pagina(responder, comoCliente) {
	const chamadas = [], ouvintes = {}, cliques = [], noHead = [];
	// o painel guarda cada innerHTML que recebeu, para conferir que nada muda (pisca) entre duas atualizações iguais
	const painel = { _h: "", escritas: [], style: {}, attrs: {}, getAttribute(k) { return this.attrs[k]; },
		get innerHTML() { return this._h; }, set innerHTML(v) { this._h = String(v); this.escritas.push(this._h); } };
	let painelNaTela = false;
	const Filuna = {
		esc: (s) => String(s == null ? "" : s).replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c])),
		nativo(acao, dados) { chamadas.push([acao, dados]); return responder(acao, dados); },
		ouvir(nome, f) { (ouvintes[nome] = ouvintes[nome] || []).push(f); }
	};
	const document = {
		getElementById(id) { return id == "detPainel" ? (painelNaTela ? painel : null) : (noHead.find((e) => e.id == id) || null); },
		createElement(tag) { return { tag: String(tag), id: "", textContent: "" }; },
		head: { appendChild(e) { noHead.push(e); return e; } },
		addEventListener(tipo, f) { if (tipo == "click") cliques.push(f); }
	};
	const caixa = { Filuna, document, setTimeout, clearTimeout, Promise, Date, console };
	caixa.window = caixa;
	vm.runInNewContext((comoCliente ? codigo : codigoLigado) + "\nthis.Detetive = Detetive;", caixa);
	return {
		Detetive: caixa.Detetive, chamadas, painel, ouvintes, cliques, noHead,
		evento(nome, d) { (ouvintes[nome] || []).forEach((f) => f(d)); },
		// a tela desenha o cartão: guarda o que saiu como o painel "na tela"
		desenhar(v) {
			const h = caixa.Detetive.html(v);
			painelNaTela = !!h;
			if (h) {
				const m = /^<div class="det" id="detPainel" data-dev="([^"]*)"( style="display:none")?>([\s\S]*)<\/div>$/.exec(h);
				assert(m, "o painel sai dentro de #detPainel: " + h.slice(0, 120));
				assert(!/<style/i.test(h), "o estilo nunca vai dentro do HTML do painel");
				painel.attrs["data-dev"] = m[1]; painel.style = { display: m[2] ? "none" : "" }; painel.innerHTML = m[3];
			}
			return h;
		},
		clicarComo(dev) {
			let parou = false;
			const link = { getAttribute: () => dev };
			cliques.forEach((f) => f({ preventDefault() { parou = true; }, target: { closest: (s) => (s == "[data-det-como]" ? link : null) } }));
			return parou;
		},
		clicar(dev, desligado) {
			const botao = { disabled: !!desligado, getAttribute: () => dev };
			cliques.forEach((f) => f({ target: { closest: (s) => (s == "[data-det-investigar]" ? botao : null) } }));
		}
	};
}
const estado = (impressoras, fila) => ({ ligado: true, fila: fila || [], impressoras });
const texto = (h) => h.replace(/<style[\s\S]*?<\/style>/g, "").replace(/<[^>]+>/g, " ").replace(/\s+/g, " ").trim();

(async function () {
	// ---------- 1. Creality K2: controle pelo painel, câmera por vídeo ao vivo ----------
	let p = pagina((acao) => Promise.resolve(acao == "detetive.estado" ? estado({ K2A: { mapa: K2, feito: ["mapa_gravado", "camera_registrada", "coisa_nova"], em: "20/12 14:32", investigando: false, aviso_camera: "" } }) : { ok: true, na_fila: 1 }));
	igual(p.chamadas[0], ["detetive.estado", {}], "lê o estado ao carregar");
	let h = p.desenhar({ dev_id: "K2A" });
	assert(/display:none/.test(h), "antes da resposta do programa o painel fica escondido");
	await espera();
	assert.strictEqual(p.painel.style.display, "", "chegou o estado: o painel aparece");
	let t = texto(p.painel.innerHTML);
	console.log("    K2: " + t);
	assert(/Conexões desta impressora/.test(t));
	assert(/Controle painel da impressora/.test(t), "controle pelo painel da impressora");
	assert(/Câmera câmera por vídeo ao vivo/.test(t), "câmera por vídeo ao vivo");
	assert(/Arquivos painel da impressora/.test(t), "arquivos pelo painel");
	assert(/página da impressora no navegador para ver o painel/.test(t), "serviço aberto com a função em palavras");
	assert(!/fotos em sequência/.test(t), "serviço fechado não entra na lista");
	assert(/funciona sem código/.test(t) && /Nada aqui pede o código de acesso\./.test(t));
	assert(/Tudo certo: controle, câmera e arquivos respondendo\./.test(t) && !/Nenhum problema encontrado/.test(t) && !/O que fazer:/.test(t), "sem problema e com os três caminhos: linha positiva");
	assert(/O que o Filuna fez Guardou este mapa das conexões para as próximas vezes\. Achou a câmera e ligou a imagem no cartão da impressora\./.test(t), "o que o Filuna fez, só ids conhecidos");
	assert(!/coisa_nova/.test(t));
	assert(/Última investigação: 20\/12 14:32/.test(t));
	assert(/Investigar de novo/.test(t) && /data-det-investigar="K2A"/.test(p.painel.innerHTML) && /data-ajuda="dispositivo.investigar_conexoes"/.test(p.painel.innerHTML));
	assert(!/7125|8000|8080|moonraker|creality-webrtc/.test(t), "nem porta nem nome técnico na tela");
	ok("Creality K2");

	// ---------- 2. botão "Investigar de novo": pede ao programa, mostra "Investigando…", o evento traz o resultado ----------
	p.clicar("K2A");
	igual(p.chamadas[p.chamadas.length - 1], ["detetive.investigar", { dev_id: "K2A" }], "manda só o dev_id");
	t = texto(p.painel.innerHTML);
	assert(/Investigando… pode levar alguns segundos\./.test(t) && !/data-det-investigar/.test(p.painel.innerHTML), "investigando: sem botão");
	const antes = p.chamadas.length;
	p.clicar("K2A");
	assert.strictEqual(p.chamadas.length, antes, "segundo clique durante a investigação não pede de novo");
	await espera();
	p.evento("detetive.estado", estado({ K2A: { mapa: K2, feito: [], em: "20/12 14:32", investigando: true, aviso_camera: "" } }, ["K2A"]));
	assert(/Investigando…/.test(texto(p.painel.innerHTML)), "o programa diz que está investigando");
	const K2b = JSON.parse(JSON.stringify(K2)); K2b.problemas = ["camera_exige_senha_fabricante"]; K2b.rotas.camera = "";
	p.evento("detetive.estado", estado({ K2A: { mapa: K2b, feito: ["aviso_cliente"], em: "20/12 14:40", investigando: false, aviso_camera: "exige a senha de vídeo do fabricante <b>" } }));
	t = texto(p.painel.innerHTML);
	console.log("    K2 depois: " + t);
	assert(!/Investigando…/.test(t) && /Investigar de novo/.test(t), "acabou: o botão volta");
	assert(/Câmera câmera não encontrada/.test(t));
	assert(/Problemas encontrados A câmera desta impressora exige a senha de vídeo do fabricante\. O Filuna ainda não abre essa câmera\. O que fazer: Veja a câmera pelo aplicativo do fabricante\./.test(t), "problema com o que fazer logo abaixo (frases desta tela)");
	assert(!/Sobre a câmera/.test(t) && !/não contorna/.test(t), "o motivo da câmera aparece uma vez só");
	assert(!/Tudo certo/.test(t) && !/Nenhum problema/.test(t));
	assert(/Avisou você sobre o que encontrou\./.test(t) && /Última investigação: 20\/12 14:40/.test(t));
	ok("Investigar de novo e resultado pelo evento");

	// ---------- 3. impressora sem nada aberto ----------
	p = pagina(() => Promise.resolve(estado({ X1: { mapa: VAZIA, feito: [], em: "", investigando: false, aviso_camera: "" } })));
	p.desenhar({ dev_id: "X1" }); await espera();
	t = texto(p.painel.innerHTML);
	console.log("    sem nada: " + t);
	assert(/Controle caminho não encontrado Câmera câmera não encontrada Arquivos caminho não encontrado/.test(t));
	assert(/O Filuna não achou a impressora neste endereço\. Ela pode estar desligada ou ter mudado de endereço\. O que fazer: Confira se ela está ligada, na mesma rede deste computador e com o modo LAN ativo\./.test(t));
	assert(!/O que a impressora oferece pela rede/.test(t) && !/O que o Filuna fez/.test(t) && !/Última investigação/.test(t) && !/Nenhum problema/.test(t));
	ok("impressora sem nada");

	// ---------- 4. ainda não investigada, e investigando sem mapa ----------
	p = pagina(() => Promise.resolve(estado({}, ["OUTRA"])));
	p.desenhar({ dev_id: "N1" }); await espera();
	h = p.desenhar({ dev_id: "N1" });
	t = texto(h);
	console.log("    nova: " + t);
	assert(/Ainda não investigada\./.test(t) && /Ele só lê; não envia comando para a impressora\./.test(t));
	assert(/>Investigar<\/button>/.test(h) && !/Investigar de novo/.test(h));
	t = texto(p.desenhar({ dev_id: "OUTRA" }));
	console.log("    na fila: " + t);
	assert(/Investigando… pode levar alguns segundos\./.test(t) && !/Ainda não investigada/.test(t), "na fila conta como investigando");
	p.evento("detetive.estado", estado({ OUTRA: { mapa: null, feito: [], em: "", investigando: true, aviso_camera: "" } }));
	assert(/Investigando…/.test(texto(p.painel.innerHTML)));
	ok("ainda não investigada e investigando");

	// ---------- 5. código de acesso, serviço e problema desconhecidos ----------
	p = pagina(() => Promise.resolve(estado({ B1: { mapa: BAMBU, feito: [], em: "", investigando: false, aviso_camera: "" } })));
	p.desenhar({ dev_id: "B1" }); await espera();
	t = texto(p.painel.innerHTML);
	console.log("    com código: " + t);
	assert(/conexão direta da Bambu Lab para o controle · pede o código de acesso/.test(t));
	assert(/outro serviço da impressora/.test(t) && !/servico-que-nao-existe/.test(t));
	assert(/Esta marca precisa do código de acesso para mostrar a câmera\. O que fazer: Pegue o código de acesso na tela da impressora/.test(t) && !/id_que_nao_existe/.test(t) && !/<b>x/.test(p.painel.innerHTML));
	assert.strictEqual((t.match(/O que fazer:/g) || []).length, 1, "id desconhecido sem texto do programa não aparece");
	assert(!/Nada aqui pede o código/.test(t));
	ok("código de acesso e ids desconhecidos");

	// ---------- 6. pedido recusado pelo programa, e evento só de aviso ----------
	p = pagina((acao) => Promise.resolve(acao == "detetive.estado" ? estado({}) : { erro: "A impressora está imprimindo agora." }));
	p.desenhar({ dev_id: "N1" }); await espera();
	p.clicar("N1"); await espera();
	t = texto(p.painel.innerHTML);
	assert(/A impressora está imprimindo agora\./.test(t) && />Investigar<\/button>/.test(p.painel.innerHTML), "mostra o motivo e devolve o botão");
	const n = p.chamadas.length;
	p.evento("detetive.estado", {});
	igual(p.chamadas[n], ["detetive.estado", {}], "evento sem o estado: lê de novo");
	p.clicar("N1", true);
	ok("pedido recusado e evento sem estado");

	// ---------- 7. programa sem o Detetive: o painel não aparece e nada quebra ----------
	p = pagina(() => Promise.reject(new Error("ação desconhecida")));
	h = p.desenhar({ dev_id: "K2A" });
	await espera();
	assert.strictEqual(p.painel.style.display, "none");
	assert.strictEqual(p.desenhar({ dev_id: "K2A" }), "", "sem a ação no programa, nada é desenhado");
	assert.strictEqual(p.Detetive.html({}), "", "impressora sem dev_id não tem painel");
	p.Detetive.cameraFalhou("K2A", "tocador: erro"); await espera();
	p = pagina(() => { throw new Error("sem ponte"); });
	p.Detetive.cameraFalhou("K2A", "x");
	ok("programa sem o Detetive");

	// ---------- 8. câmera falhou: um aviso por impressora a cada 30 s, sem esperar resposta ----------
	p = pagina(() => Promise.resolve({}));
	p.Detetive.cameraFalhou("K2A", "flv_12s");
	p.Detetive.cameraFalhou("K2A", "flv_12s");
	p.Detetive.cameraFalhou("", "x");
	p.Detetive.cameraFalhou("B1", "y".repeat(500));
	const avisos = p.chamadas.filter((c) => c[0] == "detetive.camera_falhou");
	assert.strictEqual(avisos.length, 2);
	igual(avisos[0][1], { dev_id: "K2A", motivo: "flv_12s" });
	assert.strictEqual(avisos[1][1].motivo.length, 200);
	ok("aviso de câmera que falhou");

	// ---------- 9. "O que fazer" com as frases do programa; sem "o_que_fazer" vale o par desta tela ----------
	const DOIS = JSON.parse(JSON.stringify(K2)); DOIS.rotas.camera = ""; DOIS.problemas = ["camera_sem_resposta", "controle_sem_resposta"];
	p = pagina(() => Promise.resolve(estado({ K2A: { mapa: DOIS, feito: [], em: "", investigando: false, aviso_camera: "A câmera do programa não respondeu <i>.",
		problemas: [
			{ id: "camera_sem_resposta", texto: "A câmera do programa não respondeu <i>.", o_que_fazer: "Ligue a câmera na tela da impressora <b>." },
			{ id: "controle_sem_resposta", texto: "A impressora não respondeu ao Filuna." },
			{ id: "problema_novo", texto: "Um problema que esta tela ainda não conhece.", o_que_fazer: "Atualize o Filuna." },
			{ id: "sem_texto" }, null, "solto"] } })));
	p.desenhar({ dev_id: "K2A" }); await espera();
	t = texto(p.painel.innerHTML);
	console.log("    o que fazer: " + t);
	assert(/A câmera do programa não respondeu &lt;i&gt;\. O que fazer: Ligue a câmera na tela da impressora &lt;b&gt;\./.test(t), "par do programa, escapado");
	assert(!/A câmera da impressora não respondeu\./.test(t), "com o par do programa a frase desta tela não entra");
	assert(/A impressora não respondeu ao Filuna\. O que fazer: Confira se ela está ligada e na mesma rede deste computador\. Depois toque em Investigar de novo\./.test(t), "sem o_que_fazer do programa: par desta tela");
	assert(!/na mesma rede do computador/.test(t), "a orientação não aparece duas vezes com palavras diferentes");
	assert(/Um problema que esta tela ainda não conhece\. O que fazer: Atualize o Filuna\./.test(t), "problema novo aparece com as frases do programa");
	assert.strictEqual((t.match(/O que fazer:/g) || []).length, 3);
	assert(!/sem_texto|solto|Sobre a câmera/.test(t) && !/<i>|<b>\./.test(p.painel.innerHTML));
	// programa antigo (só {id,texto}) e recado de câmera sem problema de câmera na lista
	const SO = JSON.parse(JSON.stringify(K2)); SO.problemas = [];
	p = pagina(() => Promise.resolve(estado({ K2A: { mapa: SO, feito: [], em: "", investigando: false, aviso_camera: "Recado solto da câmera.", problemas: [] } })));
	p.desenhar({ dev_id: "K2A" }); await espera();
	t = texto(p.painel.innerHTML);
	assert(/Tudo certo: controle, câmera e arquivos respondendo\./.test(t) && /Sobre a câmera: Recado solto da câmera\./.test(t));
	const SEMCAM = JSON.parse(JSON.stringify(SO)); SEMCAM.rotas.camera = "";
	p = pagina(() => Promise.resolve(estado({ K2A: { mapa: SEMCAM, feito: [], em: "", investigando: false, aviso_camera: "" } })));
	p.desenhar({ dev_id: "K2A" }); await espera();
	t = texto(p.painel.innerHTML);
	assert(/Nenhum problema encontrado nas conexões\./.test(t) && !/Tudo certo/.test(t), "sem caminho de câmera não diz que os três respondem");
	ok("o que fazer e linha positiva");

	// ---------- 10. link "Como o Filuna investiga": abre e fecha dentro do painel, sem pedir nada ao programa ----------
	t = texto(p.painel.innerHTML);
	assert(/Como o Filuna investiga$/.test(t) && /<a href="#" class="det-como" data-det-como="K2A">/.test(p.painel.innerHTML), "link no fim do painel, fechado");
	const nc = p.chamadas.length;
	assert.strictEqual(p.clicarComo("K2A"), true, "o link não navega");
	t = texto(p.painel.innerHTML);
	console.log("    como investiga: " + t.slice(t.indexOf("Como o Filuna investiga")));
	assert(/qual deles responde para o controle, a câmera e os arquivos\./.test(t));
	assert(/Ele só lê: não envia comando para a impressora e não vê os seus arquivos\./.test(t));
	assert(/Com a impressora imprimindo, ele não testa nada\./.test(t));
	assert(/Você pode pedir de novo quando quiser, no botão Investigar\./.test(t));
	assert.strictEqual(p.chamadas.length, nc, "abrir a explicação não chama o programa");
	p.evento("detetive.estado", estado({ K2A: { mapa: SEMCAM, feito: [], em: "", investigando: false, aviso_camera: "" } }));
	assert(/não vê os seus arquivos/.test(texto(p.painel.innerHTML)), "continua aberta quando o painel é redesenhado");
	p.clicarComo("K2A");
	assert(!/não vê os seus arquivos/.test(texto(p.painel.innerHTML)), "segundo toque fecha");
	p = pagina(() => Promise.resolve(estado({})));
	p.desenhar({ dev_id: "N1" }); await espera();
	assert(/Ainda não investigada\..* Como o Filuna investiga$/.test(texto(p.painel.innerHTML)), "o link também aparece antes da primeira investigação");
	ok("como o Filuna investiga");

	// ---------- 11. recado do programa (pedido que não pôde rodar) e Detetive desligado neste computador ----------
	const comAviso = (fila) => Object.assign(estado({ K2A: { mapa: K2, feito: [], em: "", investigando: false, aviso_camera: "" } }, fila), { aviso: "O Filuna está fazendo outra verificação <agora>." });
	p = pagina(() => Promise.resolve(comAviso()));
	p.desenhar({ dev_id: "K2A" }); await espera();
	assert(/O Filuna está fazendo outra verificação &lt;agora&gt;\./.test(texto(p.painel.innerHTML)), "recado aparece, escapado");
	p.evento("detetive.estado", comAviso(["K2A"]));
	assert(!/outra verificação/.test(texto(p.painel.innerHTML)), "investigando: o recado some");
	p = pagina(() => Promise.resolve(Object.assign(estado({ K2A: { mapa: K2, feito: [], em: "", investigando: false, aviso_camera: "" } }), { ligado: false })));
	p.desenhar({ dev_id: "K2A" }); await espera();
	assert.strictEqual(p.painel.style.display, "none", "desligado: o painel some");
	assert.strictEqual(p.painel.innerHTML, "");
	assert.strictEqual(p.desenhar({ dev_id: "K2A" }), "", "desligado: nada é desenhado, nem o botão");
	ok("recado do programa e Detetive desligado");

	// ---------- 12. como vai para o cliente (MOSTRAR_AO_CLIENTE = false): não desenha e não chama o programa ----------
	const K2ok = () => estado({ K2A: { mapa: K2, feito: ["mapa_gravado"], em: "20/12 14:32", investigando: false, aviso_camera: "" } });
	p = pagina(() => Promise.resolve(K2ok()), true);
	await espera();
	assert.strictEqual(p.chamadas.length, 0, "desligado: não pede detetive.estado ao carregar");
	assert.strictEqual(Object.keys(p.ouvintes).length, 0, "desligado: não ouve \"detetive.estado\" nem \"mostrar\"");
	assert.strictEqual(p.cliques.length, 0, "desligado: não escuta clique");
	for (let i = 0; i < 5; i++) assert.strictEqual(p.desenhar({ dev_id: "K2A" }), "", "desligado: Detetive.html devolve vazio sempre");
	assert.strictEqual(p.Detetive.html({}), "");
	assert.strictEqual(p.Detetive.html(null), "");
	p.evento("detetive.estado", K2ok()); p.evento("detetive.estado", {}); p.evento("mostrar");
	p.clicar("K2A"); p.clicarComo("K2A");
	await espera();
	assert.strictEqual(p.chamadas.length, 0, "desligado: nenhuma chamada ao programa, nem depois de evento ou clique");
	assert.strictEqual(p.painel.escritas.length, 0, "desligado: nada é escrito na tela");
	assert.strictEqual(p.noHead.length, 0, "desligado: nem o estilo entra na página");
	// a câmera que não abriu continua avisando o programa (dispositivo.html e camera-webrtc.js dependem disso)
	p.Detetive.cameraFalhou("K2A", "tocador: erro");
	p.Detetive.cameraFalhou("K2A", "tocador: erro");
	igual(p.chamadas, [["detetive.camera_falhou", { dev_id: "K2A", motivo: "tocador: erro" }]], "desligado: cameraFalhou ainda chama (uma vez a cada 30 s)");
	p = pagina(() => { throw new Error("sem ponte"); }, true);
	p.Detetive.cameraFalhou("K2A", "x");
	assert.strictEqual(p.desenhar({ dev_id: "K2A" }), "");
	ok("desligado para o cliente: não desenha, não chama o programa; cameraFalhou continua");

	// ---------- 13. ligado em teste: estilo uma vez no <head>, nunca no painel, e nada pisca entre duas atualizações ----------
	p = pagina(() => Promise.resolve(K2ok()));
	assert.strictEqual(p.noHead.length, 0, "antes de desenhar não há estilo");
	h = p.desenhar({ dev_id: "K2A" });
	assert.strictEqual(p.noHead.length, 1, "o estilo entra no <head> já no primeiro desenho (painel ainda escondido)");
	assert(p.noHead[0].tag == "style" && p.noHead[0].id == "detCss" && /\.det-topo\{/.test(p.noHead[0].textContent) && !/<\/?style/.test(p.noHead[0].textContent), "é um <style id=detCss> só com as regras");
	await espera();
	const primeira = p.painel.innerHTML;
	assert(/Conexões desta impressora/.test(primeira) && !/<style/i.test(primeira) && !/detCss/.test(primeira), "painel desenhado sem estilo dentro");
	// duas atualizações seguidas com o mesmo estado: o painel sai idêntico nas duas (antes, uma saía com <style> e a outra sem)
	p.evento("detetive.estado", K2ok());
	const segunda = p.painel.innerHTML;
	p.evento("detetive.estado", K2ok());
	const terceira = p.painel.innerHTML;
	assert.strictEqual(segunda, primeira, "primeira atualização: igual ao desenho anterior");
	assert.strictEqual(terceira, segunda, "segunda atualização: igual de novo (não pisca)");
	// a tela redesenha o cartão inteiro (Detetive.html de novo): mesmo miolo, e o estilo continua um só
	const m2 = /^<div class="det" id="detPainel" data-dev="K2A">([\s\S]*)<\/div>$/.exec(p.Detetive.html({ dev_id: "K2A" }));
	assert(m2 && m2[1] === primeira, "redesenho pela tela: mesmo HTML");
	p.desenhar({ dev_id: "K2A" }); p.desenhar({ dev_id: "K2A" });
	// a única escrita diferente é a primeira de todas: o painel vazio e escondido, antes de o programa responder
	assert.strictEqual(p.painel.escritas[0], "", "antes da resposta do programa o painel escondido está vazio");
	assert(p.painel.escritas.length >= 6 && p.painel.escritas.slice(1).every((x) => x === primeira), "depois disso, todas as escritas no painel foram iguais");
	assert(p.painel.escritas.every((x) => !/<style/i.test(x)), "nenhuma escrita levou <style>");
	assert.strictEqual(p.noHead.length, 1, "o estilo continua um só no <head>");
	ok("ligado em teste: estilo no head e sem piscar");

	console.log("\n" + feitos + " grupos conferidos, tudo certo.");
	process.exit(0);
})().catch((e) => { console.error("FALHOU: " + (e && e.stack || e)); process.exit(1); });
