// Teste das contas da Gráfica e Papelaria em kits (papelaria-kits.js). Roda fora do navegador, sem instalar nada:
//   node resources/web/filuna/papelaria-kits.test.js
// Usa uma cópia dos kits do servidor (papelaria-kits.test.json) e confere: pintura (cores e textos, com escape),
// validação dos campos, encaixe na folha, folhas com nomes dos convidados, arquivo de corte e resumo.
"use strict";
const fs = require("fs"), path = require("path"), assert = require("assert");
const pk = require(path.join(__dirname, "papelaria-kits.js"));
const kits = JSON.parse(fs.readFileSync(path.join(__dirname, "papelaria-kits.test.json"), "utf8")).kits;
let n = 0; const ok = (c, m) => { assert.ok(c, m); n++; };
const festa = kits.find((k) => k.id == "festa-confete"), conv = festa.pecas[0];

// 1. pintura
let p = pk.novoProjeto(festa);
let s = pk.pintar(conv.svg, p.paleta, { nome: "Théo <b>", idade: "7" }, "arte");
ok(s.includes('fill="#FF2E8A" data-cor="principal"') && s.includes("Théo &lt;b&gt;") && !s.includes("<b>"), "pinta e escapa");
ok(!s.includes('data-destino="corte"') && s.includes('data-destino="arte"'), "modo arte tira o corte");
let c = pk.pintar(conv.svg, p.paleta, null, "corte");
ok(c.includes('data-destino="corte"') && !c.includes("<text") && !c.includes('data-destino="arte"'), "modo corte só tem o contorno");
ok(pk.pintar(conv.svg, p.paleta, null, "arte").includes(">Helena<"), "sem valores fica o texto do modelo");
for (const k of kits) for (const q of k.pecas) {
	const a = pk.pintar(q.svg, k.paleta, null, "arte"), ct = pk.pintar(q.svg, k.paleta, null, "corte");
	ok(a.startsWith("<svg") && a.endsWith("</svg>") && !/data-destino="corte"/.test(a), k.id + "/" + q.id + " arte");
	ok(ct.startsWith("<svg") && ct.endsWith("</svg>") && /<(path|rect|circle)/.test(ct) && !/<text/.test(ct), k.id + "/" + q.id + " corte");
}
// 2. validação
ok(Object.keys(pk.validar(conv, p.pecas[0].valores)).length == 0, "padrão é válido");
ok(pk.validar(conv, { nome: "", idade: "5", data: "x", local: "y" }).nome == "Preencha este campo.", "obrigatório");
ok(/até 12 letras/.test(pk.validar(conv, { nome: "Maria Fernanda Luíza", idade: "5", data: "x", local: "y" }).nome), "não cabe");
ok(!pk.validar(festa.pecas[1], { nome: "Ana", idade_anos: "" }).idade_anos, "campo opcional pode ficar vazio");
// 3. encaixe: convite 100×140 em A4 = 2 por folha (em pé 1×... deitada 2×1); 20 convites = 10 folhas
let e = pk.encaixe("A4", 100, 140, 20);
ok(e.porFolha == 2 && e.folhas == 10, "convite no A4: " + e.porFolha + " por folha, " + e.folhas + " folhas");
e = pk.encaixe("A4", 50, 50, 24);
ok(e.porFolha == 15 && e.folhas == 2 && e.colunas == 3 && e.linhas == 5, "tag redonda no A4: " + e.porFolha);
e = pk.encaixe("A3", 100, 140, 20); ok(e.porFolha == 4 && e.folhas == 5, "A3 leva 4 convites: " + e.porFolha);
e = pk.encaixe("A4", 300, 300, 1); ok(e.porFolha == 0 && e.folhas == 0, "peça maior que a folha não cabe");
for (const f of Object.keys(pk.FOLHAS)) for (const k of kits) for (const q of k.pecas) {
	const m = pk.encaixe(f, q.largura_mm, q.altura_mm, q.quantidade);
	ok(m.porFolha >= 1, q.id + " cabe em " + f);
	ok(m.x0 >= 7.99 && m.y0 >= 7.99 && m.x0 + m.colunas * q.largura_mm + (m.colunas - 1) * 3 <= m.larg - 7.99 && m.y0 + m.linhas * q.altura_mm + (m.linhas - 1) * 3 <= m.alt - 7.99, q.id + " dentro da margem em " + f);
}
// 4. folhas: 24 tags = folha de 15 + folha de 9; arte e corte na mesma posição
let r = pk.folhasDaPeca(p, festa, 1);
ok(r.folhas.length == 2 && r.folhas[0].copias == 15 && r.folhas[1].copias == 9 && r.qtd == 24, "duas folhas de tag");
const pos = (svg) => (svg.match(/<svg x="[\d.]+" y="[\d.]+"/g) || []).join("|");
ok(pos(r.folhas[0].arte) == pos(r.folhas[0].corte) && pos(r.folhas[0].arte).split("|").length == 15, "corte na mesma posição da arte");
ok(r.folhas[0].arte.includes('width="210mm" height="297mm"') && r.folhas[0].arte.includes('width="50" height="50"'), "folha em mm de verdade, peça a 100%");
ok(!r.folhas[0].corte.includes("<text") && !r.folhas[0].corte.includes('fill="#fff"'), "arquivo de corte sem arte");
// 5. uma cópia para cada linha: convidados numa tag, números numa placa de mesa; as outras peças não mudam
p.pecas[1].lista = { campo: "nome", valores: ["Ana", "Bia", "Caio"] };
r = pk.folhasDaPeca(p, festa, 1);
ok(r.qtd == 3 && r.folhas.length == 1 && [">Ana<", ">Bia<", ">Caio<"].every((x) => r.folhas[0].arte.includes(x)), "um nome por cópia");
ok(pk.folhasDaPeca(p, festa, 0).qtd == 20 && pk.folhasDaPeca(p, festa, 0).folhas[0].arte.includes(">Helena<"), "o convite continua com o nome do aniversariante");
ok(pk.validarLista(festa.pecas[1], p.pecas[1]) == "" && /passa de 12 letras/.test(pk.validarLista(festa.pecas[1], { lista: { campo: "nome", valores: ["Ana", "Maria Fernanda Luíza"] } })), "lista com nome que não cabe");
const cas = kits.find((k) => k.id == "casamento-ramos"), pc = pk.novoProjeto(cas);
pc.pecas[2].lista = { campo: "numero", valores: ["1", "2", "3", "4", "5"] };
r = pk.folhasDaPeca(pc, cas, 2);
ok(r.qtd == 5 && r.folhas.map((f) => f.copias).reduce((a, b) => a + b) == 5 && r.folhas[0].arte.includes(">1<") && r.folhas[0].arte.includes(">Ana e Rafael<"), "mesas numeradas");
// 5b. linha de corte impressa: fina e cinza por padrão; sem ela, a folha não leva o contorno
ok(/data-destino="corte" fill="none" stroke="#b9b9b9" stroke-width="0.12"/.test(r.folhas[0].arte), "guia de corte cinza");
pc.guia = false; ok(!/data-destino="corte"/.test(pk.folhasDaPeca(pc, cas, 2).folhas[0].arte), "sem guia não imprime o contorno");
p.pecas[1].lista = null;
// 6. campo igual em várias peças é digitado uma vez
pk.espalhar(p, "nome", "Luíza"); ok(p.pecas.every((it) => !("nome" in it.valores) || it.valores.nome == "Luíza"), "espalha o nome");
// 7. resumo e legenda
p.custoFolha = 0.5;
let z = pk.resumo(p, festa);
ok(z.folhas == 10 + 2 + 1 + 2 && z.pecas == 65 && z.naoCabe.length == 0 && z.custo == 7.5, "resumo: " + JSON.stringify(z));
ok(/20 convite/.test(pk.legenda(p, festa)), "legenda cita as peças");
console.log("papelaria-kits: " + n + " conferências passaram");
