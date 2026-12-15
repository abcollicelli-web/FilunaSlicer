// Teste do item 7 (2.5.107): IA da câmera com um Filuna falso, a página da IA real (ONNX Runtime web + MobileNetV2)
// e uma cabeça de teste (A.jpg = bom, B.jpg = espaguete). node t7.js <pasta resources/web/filuna> <pasta t7> <saida>
const { chromium } = require("/opt/filuna-tools/chromium/node_modules/playwright");
const fs = require("fs"), path = require("path");
const [, , pasta, t7, saida] = process.argv;
fs.mkdirSync(saida, { recursive: true });
const ponteReal = fs.readFileSync(pasta + "/ponte.js", "utf8");
const CAB = JSON.parse(fs.readFileSync(t7 + "/cabeca-teste.json", "utf8"));
const TIPOS = { ".html": "text/html", ".js": "text/javascript", ".mjs": "text/javascript", ".wasm": "application/wasm", ".onnx": "application/octet-stream" };

function falso(c) {
	return `
window.CHAMADAS = [];
window.CEN = ${JSON.stringify(c)};
window.CAB = ${JSON.stringify(CAB)};
window.FOTO = "A";
window.wx = { postMessage: function (m) {
	var o = typeof m == "string" ? JSON.parse(m) : m;
	var a = o.acao, d = o.dados || {}, id = o.id; CHAMADAS.push({ a: a, d: d });
	function ok(r) { setTimeout(function () { Filuna._resposta(id, true, r); }, 30); }
	if (a == "chaves.ler") return ok({ chaves: { camera_ia: CEN.ligada, camera_ia_beta: CEN.beta, camera_ia_fotos: CEN.fotos, camera_ia_pausa: CEN.pausa } });
	if (a == "config.ler") return ok({ valor: d.chave == "filuna_token" ? "tok" : "" });
	if (a == "site.base") return ok({ base: "https://filuna3d.com" });
	if (a == "dispositivos.estado") return ok({ impressoras: [{ dev_id: "dev1", nome: "A1 da oficina", modelo_nome: "Bambu Lab A1", modelo: "Bambu Lab A1", estado: "imprimindo", ligada: true, selecionada: true, ip: "192.168.0.41", fabricante: "bambu",
		camera_repasse: "http://127.0.0.1:18089/cam?f=" + FOTO, trabalho: { estado: "imprimindo", progresso: 0.4 } }] });
	if (a == "impressoras.registradas") return ok({ impressoras: [] });
	if (a == "secao.pendente") return ok({ secao: "" });
	if (a == "ia.estado") return ok((CEN.ligada || CEN.beta) ? { ligada: true, pausa_auto_disponivel: CEN.pausa, fotos_disponivel: CEN.fotos, modelo: { versao: "0.0.1", classes: CAB.classes, origem: "teste" }, retornos: { era_falha: 2, nao_era_falha: 1 } } : { ligada: false });
	if (a == "ia.preparar") return ok({ ligada: true, url: "https://ia.filuna.local/vigia.html" });
	if (a == "ia.modelo") return ok(CAB);
	if (a == "ia.mesa") return ok({ largura: 256, profundidade: 256, altura: 256 });
	if (a == "ia.alerta") return ok({ foto_enviada: false });
	if (a == "ia.retorno") return ok({ salvo: true, enviado_treino: false, retornos: { era_falha: 3, nao_era_falha: 1 } });
	if (a == "dispositivos.comando") return ok({});
	return ok({});
} };`;
}

let falhas = 0;
function conf(cond, txt) { console.log((cond ? "OK   " : "FALHA") + " " + txt); if (!cond) falhas++; }
const FALSAS = {
	falha: `window.addEventListener("message", function (e) { if (e.data && e.data.tipo == "modelo") parent.postMessage({ filunaIA: 1, tipo: "pronto", ok: false, erro: "WebAssembly indisponível" }, "*"); });`,
	lenta: `window.addEventListener("message", function (e) { var m = e.data; if (!m) return;
		if (m.tipo == "modelo") parent.postMessage({ filunaIA: 1, tipo: "pronto", ok: true }, "*");
		if (m.tipo == "quadro") parent.postMessage({ filunaIA: 1, tipo: "resultado", id: m.id, classes: ["ok", "espaguete", "peca_solta"], chances: [0.9, 0.05, 0.05], ms: 6000 }, "*"); });`,
	muda: ``
};

(async () => {
	const b = await chromium.launch({ executablePath: "/root/.cache/ms-playwright/chromium_headless_shell-1254/chrome-headless-shell-linux64/chrome-headless-shell", args: ["--allow-file-access-from-files"] });
	async function pagina(c, opc) {
		opc = opc || {};
		const pg = await b.newPage({ viewport: { width: 1300, height: 900 } });
		pg.on("pageerror", (e) => { console.log("ERRO NA PAGINA:", e.message); falhas++; });
		if (opc.relogio) await pg.clock.install();
		await pg.route("**/ponte.js", (r) => r.fulfill({ contentType: "text/javascript", body: falso(c) + "\n" + ponteReal }));
		await pg.route("https://ia.filuna.local/**", (r) => {
			const p = new URL(r.request().url()).pathname;
			if (opc.vigia && p == "/vigia.html") return r.fulfill({ status: 200, contentType: "text/html", body: "<!doctype html><script>" + FALSAS[opc.vigia] + "</script>" });
			const arq = path.join(pasta, "ia", decodeURIComponent(p));
			if (!arq.startsWith(path.join(pasta, "ia")) || !fs.existsSync(arq)) return r.fulfill({ status: 404, body: "" });
			r.fulfill({ status: 200, contentType: TIPOS[path.extname(arq)] || "application/octet-stream", body: fs.readFileSync(arq) });
		});
		await pg.route("http://127.0.0.1:18089/**", (r) => {
			const f = new URL(r.request().url()).searchParams.get("f") || "A";
			r.fulfill({ status: 200, contentType: "image/jpeg", headers: { "Access-Control-Allow-Origin": "*" }, body: fs.readFileSync(t7 + "/" + f + ".jpg") });
		});
		await pg.route("https://filuna3d.com/**", (r) => r.fulfill({ status: 200, contentType: "application/json", body: "{}" }));
		if (opc.conf) await pg.addInitScript((v) => localStorage.setItem("fl.camia", JSON.stringify(v)), opc.conf);
		else await pg.addInitScript(() => localStorage.removeItem("fl.camia"));
		await pg.goto("file://" + pasta + "/dispositivo.html");
		await pg.waitForTimeout(1500);
		return pg;
	}
	const chamadas = (pg, a) => pg.evaluate((a) => CHAMADAS.filter((x) => x.a == a), a);
	const contagens = async (pg) => (await chamadas(pg, "ia.contar")).map((x) => x.d.evento);
	const tique = async (pg) => { await pg.evaluate(() => Filuna._evento("camera_ia.tique", {})); await pg.waitForFunction(() => !CameraIA._st.ocupado, null, { timeout: 30000 }); await pg.waitForTimeout(150); };
	const ZONA = { dev1: { x: 0, y: 0, w: 1, h: 1 } };

	// A) chave beta (cliente), sem aceite: não vigia; o link abre o aviso de beta; "Agora não" não liga nada
	let pg = await pagina({ ligada: false, beta: true, fotos: false, pausa: false }, { conf: { zonas: ZONA } });
	await pg.waitForFunction(() => CameraIA._st.pronto, null, { timeout: 60000 }).catch(() => {});
	conf(await pg.evaluate(() => CameraIA._st.pronto), "A: com a chave camera_ia_beta a IA carrega (modelo real, ONNX real)");
	await pg.evaluate(() => { FOTO = "B"; });
	for (let i = 0; i < 3; i++) await tique(pg);
	conf((await chamadas(pg, "ia.alerta")).length == 0 && !(await pg.$(".camia-aviso")), "A: sem aceite, espaguete 3 vezes: a vigia não olha e não avisa");
	await pg.click("[data-u]"); await pg.waitForTimeout(500);
	conf((await pg.innerText("#abrirCameraIA")).trim() == "IA da câmera (beta)", "A: link diz 'IA da câmera (beta)'");
	await pg.click("#abrirCameraIA"); await pg.waitForTimeout(500);
	const tb = (await pg.innerText(".camia-jan")).replace(/\s+/g, " ");
	conf(tb.includes("A vigia com IA está em beta.") && tb.includes("A imagem não sai do seu PC.") && tb.includes("A pausa automática vem desligada; você liga se quiser."), "A: aviso de beta com o texto combinado");
	conf(tb.includes("Entendi, ativar a vigia beta") && tb.includes("Agora não") && !tb.includes("Sensibilidade"), "A: botões 'Entendi, ativar a vigia beta' e 'Agora não', sem os ajustes antes do aceite");
	await pg.screenshot({ path: saida + "/A-aviso-beta.png" });
	await pg.click("#ia-nao"); await pg.waitForTimeout(300);
	conf(!(await pg.$(".camia-jan")), "A: 'Agora não' fecha sem abrir os ajustes");
	for (let i = 0; i < 2; i++) await tique(pg);
	conf((await chamadas(pg, "ia.alerta")).length == 0, "A: depois do 'Agora não' a vigia continua desligada");
	conf(JSON.stringify(await contagens(pg)) == '["recusou"]', "A: contagem 'recusou' (sem foto): " + JSON.stringify(await chamadas(pg, "ia.contar")));

	// B) aceite: liga, abre os ajustes, vigia avisa espaguete
	await pg.click("#abrirCameraIA"); await pg.waitForTimeout(400);
	await pg.click("#ia-sim"); await pg.waitForTimeout(1200);
	const ta = (await pg.innerText(".camia-jan")).replace(/\s+/g, " ");
	conf(ta.includes("IA da câmera (beta)") && ta.includes("Sensibilidade") && ta.includes("Desativar a vigia beta neste computador"), "B: depois do aceite abrem os ajustes (beta)");
	conf(!ta.includes("Pausar sozinho") && !ta.includes("Mandar a foto junto"), "B: pausa automática e foto continuam escondidas (chaves desligadas)");
	await pg.screenshot({ path: saida + "/B-ajustes-beta.png" });
	await pg.click("#ia-cancel");
	conf((await pg.evaluate(() => JSON.parse(localStorage.getItem("fl.camia")).aceite)) === true, "B: aceite guardado neste PC");
	for (let i = 0; i < 2; i++) await tique(pg);
	const al = await chamadas(pg, "ia.alerta");
	conf(al.length == 1 && al[0].d.tipo == "espaguete" && al[0].d.enviar_foto === false, "B: com aceite, espaguete 2 vezes: aviso, sem foto ao servidor");
	await pg.click('.camia-aviso [data-a="falha"]'); await pg.waitForTimeout(300);
	conf(JSON.stringify(await contagens(pg)) == '["recusou","ativou"]', "B: contagem 'ativou'");
	await pg.screenshot({ path: saida + "/B-aviso.png" });
	// desativar
	await pg.click('.camia-aviso [data-a="fechar"]');
	await pg.click("#abrirCameraIA"); await pg.waitForTimeout(500);
	await pg.click("#ia-sair"); await pg.waitForTimeout(300);
	await pg.evaluate(() => { for (var k in CameraIA._st.porDev) delete CameraIA._st.porDev[k]; });
	for (let i = 0; i < 3; i++) await tique(pg);
	conf((await chamadas(pg, "ia.alerta")).length == 1 && (await contagens(pg)).includes("desativou"), "B: 'Desativar a vigia beta' para a vigia e conta 'desativou'");
	await pg.close();

	// C) a IA não abre (sem WebAssembly): "A vigia não está ativa neste computador"
	pg = await pagina({ ligada: false, beta: true, fotos: false, pausa: false }, { vigia: "falha", conf: { aceite: true, zonas: ZONA } });
	await pg.waitForTimeout(1000);
	conf(!!(await pg.$(".camia-aviso")) && (await pg.innerText(".camia-aviso")).includes("A vigia não está ativa neste computador."), "C: IA não abriu: aviso 'A vigia não está ativa neste computador.'");
	await pg.screenshot({ path: saida + "/C-nao-ativa.png" });
	await pg.click('.camia-aviso [data-a="fechar"]');
	await pg.click("[data-u]"); await pg.waitForTimeout(500);
	conf((await pg.innerText("#abrirCameraIA")).includes("não está ativa"), "C: link diz 'IA da câmera: não está ativa'");
	await pg.click("#abrirCameraIA"); await pg.waitForTimeout(800);
	const tc = (await pg.innerText(".camia-jan")).replace(/\s+/g, " ");
	conf(tc.includes("A vigia não está ativa neste computador.") && !tc.includes("carregando"), "C: ajustes com a faixa 'não está ativa' e sem 'carregando…'");
	await pg.screenshot({ path: saida + "/C-ajustes.png" });
	conf((await contagens(pg)).filter((e) => e == "inativa").length == 1, "C: contagem 'inativa' uma vez");
	await pg.close();

	// D) PC que não dá conta (6 s por quadro): para em 3 quadros e avisa
	pg = await pagina({ ligada: false, beta: true, fotos: false, pausa: false }, { vigia: "lenta", conf: { aceite: true, zonas: ZONA } });
	await pg.waitForTimeout(800);
	conf(await pg.evaluate(() => CameraIA._st.pronto && !CameraIA._st.inativa), "D: IA lenta abriu");
	for (let i = 0; i < 2; i++) await tique(pg);
	conf(!(await pg.evaluate(() => CameraIA._st.inativa)), "D: 2 quadros lentos ainda não param");
	await tique(pg);
	conf((await pg.evaluate(() => CameraIA._st.inativa)) == "Este computador não deu conta de rodar a IA a tempo." && !!(await pg.$(".camia-aviso")), "D: 3º quadro lento: para e avisa 'não deu conta'");
	const q1 = await pg.evaluate(() => CameraIA._st.seq);
	await tique(pg);
	conf((await pg.evaluate(() => CameraIA._st.seq)) == q1, "D: depois de parar, não pega mais quadros (não gasta o PC)");
	await pg.screenshot({ path: saida + "/D-lento.png" });
	await pg.close();

	// E) a IA nunca responde: em 90 s avisa (relógio adiantado)
	pg = await pagina({ ligada: false, beta: true, fotos: false, pausa: false }, { vigia: "muda", conf: { aceite: true, zonas: ZONA }, relogio: true });
	await pg.waitForTimeout(800);
	conf(!(await pg.evaluate(() => CameraIA._st.inativa)), "E: no começo, sem resposta ainda não é erro");
	await pg.clock.fastForward(91000); await pg.waitForTimeout(300);
	conf((await pg.evaluate(() => CameraIA._st.inativa)) == "A IA não conseguiu iniciar neste computador." && !!(await pg.$(".camia-aviso")), "E: 90 s sem ficar pronta: 'A vigia não está ativa neste computador.'");
	await pg.close();

	// F) sem aceite e IA quebrada: não incomoda o cliente que não ativou (sem aviso na tela), mas conta
	pg = await pagina({ ligada: false, beta: true, fotos: false, pausa: false }, { vigia: "falha" });
	await pg.waitForTimeout(1000);
	conf(!(await pg.$(".camia-aviso")), "F: cliente que não ativou não vê aviso de 'não está ativa'");
	await pg.close();

	// G) equipe (chave camera_ia, como na 2.5.107) e chaves desligadas
	pg = await pagina({ ligada: true, beta: false, fotos: true, pausa: false }, { conf: { aceite: true, zonas: ZONA } });
	await pg.waitForFunction(() => CameraIA._st.pronto, null, { timeout: 60000 }).catch(() => {});
	await pg.evaluate(() => { FOTO = "B"; });
	for (let i = 0; i < 2; i++) await tique(pg);
	conf((await chamadas(pg, "ia.alerta")).length == 1, "G: chave camera_ia da equipe continua funcionando");
	await pg.close();
	pg = await pagina({ ligada: false, beta: false, fotos: false, pausa: false });
	await pg.waitForTimeout(500);
	conf(!(await pg.$("iframe")) && (await pg.evaluate(() => CHAMADAS.filter((x) => /^ia\./.test(x.a)).length)) == 0, "G: sem nenhuma chave, nada da IA");
	await pg.close();
	await b.close();
	console.log(falhas ? "FALHAS: " + falhas : "TUDO CERTO");
})();
