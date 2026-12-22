// Resumo de várias mesas (2.5.122): com "Todas as placas" escolhido, o painel mostra o total e manda ao /preco uma placa
// por mesa (a mão de obra é cobrada por mesa). Rodar: node resources/web/filuna/total-mesas.test.js
"use strict";
const fs = require("fs"), vm = require("vm"), assert = require("assert");
const ler = (n) => fs.readFileSync(__dirname + "/" + n, "utf8");
function funcao(texto, nome) {
	const i = texto.indexOf("function " + nome + "(");
	assert(i >= 0, "não achei " + nome);
	let n = 0;
	for (let k = texto.indexOf("{", i); k < texto.length; k++) {
		if (texto[k] == "{") n++;
		if (texto[k] == "}" && --n == 0) return texto.slice(i, k + 1);
	}
}
const ctx = {};
vm.createContext(ctx);
vm.runInContext(funcao(ler("ponte.js"), "placasDoResumo") + funcao(ler("assistente.html"), "chaveResumo") + funcao(ler("assistente.html"), "textoMesas"), ctx);
const v = { peca: 8000, suporte: 0, torre: 0, purga: 0 };
const uma = { fatiado: true, tempo_s: 3000, volumes: v, material: "PLA", placas: [{ tempo_s: 3000, volumes: v }] };
const todas = { fatiado: true, tempo_s: 6000, volumes: { ...v, peca: 16000 }, material: "PLA", placas: [uma.placas[0], uma.placas[0]], mesas: 2, mesas_total: 2 };
assert.strictEqual(ctx.placasDoResumo(todas).length, 2);
assert.strictEqual(ctx.placasDoResumo(uma).length, 1);
// programa sem "placas" (até a 2.5.121): uma placa com os números do resumo
const velho = JSON.parse(JSON.stringify(ctx.placasDoResumo({ tempo_s: 3000, camadas: 7, volumes: v })));
assert.deepStrictEqual(velho, [{ tempo_s: 3000, camadas: 7, volumes: v }]);
assert.strictEqual(ctx.textoMesas(uma), "");
assert.strictEqual(ctx.textoMesas(todas), "Total de 2 mesas");
assert.strictEqual(ctx.textoMesas({ mesas: 1, mesas_total: 2 }), "Total de 1 das 2 mesas (faltam fatiar as outras)");
assert.notStrictEqual(ctx.chaveResumo(uma), ctx.chaveResumo(todas));
// toda tela que pergunta o preço do fatiamento usa a lista de mesas
for (const t of ["rodape.html", "assistente.html", "projeto.html", "projetos.html"]) assert(!/"\/preco", \{[^\n]*placas: \[\{/.test(ler(t)), t + " ainda manda uma placa só");
console.log("ok: total de várias mesas");
