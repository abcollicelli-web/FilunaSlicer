// Filuna — homologação 2.4: roda a MESMA página da IA do Filuna Slicer (resources/web/filuna/ia/vigia.html, ONNX em WASM +
// cabeça publicada no canal beta) num navegador sem tela, com quadros da parte de TESTE (nunca usada no treino).
// Uso: node validar_vigia.cjs <pasta ia do programa> <cabeça beta.json> <pasta de fotos> <navegador> <saida.json>
const http = require('http'); const fs = require('fs'); const path = require('path'); const { chromium } = require('playwright');
const TIPOS = { '.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.wasm': 'application/wasm', '.onnx': 'application/octet-stream', '.png': 'image/png', '.json': 'application/json' };
(async () => {
  const [ia, cabecaArq, fotos, nav, saida] = process.argv.slice(2);
  const pai = `<!DOCTYPE html><html><body><iframe id="f" src="/vigia.html"></iframe><canvas id="c" width="224" height="224"></canvas><script>
    window.resultados = {}; window.pronto = null;
    addEventListener('message', (ev) => { const m = ev.data; if (!m || m.filunaIA !== 1) return;
      if (m.tipo === 'pronto') window.pronto = m; if (m.tipo === 'resultado' || m.tipo === 'erro') window.resultados[m.id] = m; });
    window.mandar = async (id, url) => { const im = new Image(); im.src = url; await im.decode();
      const g = document.getElementById('c').getContext('2d'); g.drawImage(im, 0, 0, 224, 224);
      const d = g.getImageData(0, 0, 224, 224).data.buffer;
      document.getElementById('f').contentWindow.postMessage({ filunaIA: 1, tipo: 'quadro', id, rgba: d }, '*', [d]); };
  </script></body></html>`;
  const s = http.createServer((req, res) => {
    const u = decodeURIComponent(req.url.split('?')[0]);
    if (u === '/' || u === '/pai.html') { res.writeHead(200, { 'Content-Type': 'text/html' }); return res.end(pai); }
    const base = u.startsWith('/fotos/') ? fotos : ia; const a = path.join(base, u.replace(/^\/fotos\//, '/'));
    if (!fs.existsSync(a) || fs.statSync(a).isDirectory()) { res.writeHead(404); return res.end(); }
    res.writeHead(200, { 'Content-Type': TIPOS[path.extname(a)] || 'application/octet-stream' }); fs.createReadStream(a).pipe(res);
  });
  await new Promise((ok) => s.listen(0, '127.0.0.1', ok));
  const b = await chromium.launch({ executablePath: nav, args: ['--no-sandbox'] }); const pg = await b.newPage();
  await pg.goto(`http://127.0.0.1:${s.address().port}/pai.html`); await pg.waitForTimeout(1500);
  const cab = JSON.parse(fs.readFileSync(cabecaArq, 'utf8'));
  await pg.evaluate((c) => document.getElementById('f').contentWindow.postMessage({ filunaIA: 1, tipo: 'modelo', cabeca: c }, '*'), cab);
  await pg.waitForFunction(() => window.pronto, null, { timeout: 120000 });
  const pronto = await pg.evaluate(() => window.pronto);
  const lista = fs.readdirSync(fotos).filter((f) => f.endsWith('.png')).sort();
  const out = [];
  for (const f of lista) {
    await pg.evaluate(([id, url]) => window.mandar(id, url), [f, '/fotos/' + f]);
    await pg.waitForFunction((id) => window.resultados[id], f, { timeout: 60000 });
    const r = await pg.evaluate((id) => window.resultados[id], f);
    out.push({ foto: f, classe_real: f.replace(/-\d+\.png$/, ''), classes: r.classes, chances: r.chances, ms: r.ms, erro: r.erro });
  }
  fs.writeFileSync(saida, JSON.stringify({ pronto, quadros: out }, null, 1));
  process.stdout.write(`ok ${out.length}\n`);
  await b.close(); s.close();
})().catch((e) => { process.stdout.write('ERRO ' + String(e.message).slice(0, 400)); process.exit(1); });
