// Gera uma cópia da tela de primeira abertura que abre sozinha no navegador (um arquivo só, com o CSS, a ponte, o
// roteiro da tela e o mascote embutidos). Sem o Filuna Slicer a ponte não responde e a tela entra em modo
// demonstração: mostra tudo e não salva nada. Serve para mostrar a tela ao dono e tirar uma imagem.
// Uso: node scripts/filuna-demo/primeira-abertura.js  ->  FILUNA/demo/primeira-abertura-demonstracao.html
"use strict";
const fs = require("fs");
const path = require("path");

const raiz = path.join(__dirname, "..", "..");
const telas = path.join(raiz, "resources", "web", "filuna");
const saida = path.join(raiz, "FILUNA", "demo", "primeira-abertura-demonstracao.html");

const ler = (n) => fs.readFileSync(path.join(telas, n), "utf8");
const script = (codigo) => "<script>\n" + codigo.replace(/<\/script/gi, "<\\/script") + "\n</script>";
let html = ler("primeira-abertura.html");
const mascote = "data:image/png;base64," + fs.readFileSync(path.join(telas, "filuna-rosto.png")).toString("base64");

html = html.replace('<link rel="stylesheet" href="primeira-abertura.css">', () => "<style>\n" + ler("primeira-abertura.css") + "</style>");
html = html.replace('src="filuna-rosto.png"', () => 'src="' + mascote + '"');
html = html.replace('<script src="ponte.js"></script>', () => script(ler("ponte.js")));
html = html.replace('<script src="primeira-abertura.js"></script>', () => script(ler("primeira-abertura.js")));
html = html.replace("<head>", "<head>\n<!-- Cópia de demonstração gerada por scripts/filuna-demo/primeira-abertura.js. Não editar: edite a tela em\n     resources/web/filuna/primeira-abertura.* e gere de novo. -->");
for (const resto of ["primeira-abertura.css", "filuna-rosto.png", 'src="ponte.js"', 'src="primeira-abertura.js"'])
	if (html.includes(resto)) throw new Error("ficou sem embutir: " + resto);

fs.mkdirSync(path.dirname(saida), { recursive: true });
fs.writeFileSync(saida, html);
console.log("ok: " + path.relative(raiz, saida) + " (" + Math.round(html.length / 1024) + " KB)");
