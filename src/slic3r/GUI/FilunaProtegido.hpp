#pragma once

// Filuna — projeto protegido (pedido do dono, 29/11/2026).
//
// Projeto com modelo da Filuna (catálogo, paramétrico, ferramenta, CAD com IA) não sai aberto do programa: o
// "Salvar projeto" grava o 3MF cifrado e só o Filuna abre de volta, no mesmo computador.
//
// Formato (fica .3mf no nome, para abrir pelos mesmos caminhos do programa):
//   "FILUNAPROT1\n" | uint32 little-endian + cabeçalho JSON {"v":1,"pc":...,"miniatura":PNG em base64}
//   | sal (16) | nonce (12) | 3MF cifrado com AES-256-GCM | tag (16)
// Chave = SHA-256(segredo do programa | MachineGuid do Windows | sal): sem o Filuna e sem este computador o arquivo
// não abre. O cabeçalho entra como dado autenticado (AAD); a miniatura fica fora da cifra para o Meu espaço.

#include <string>

#include <boost/filesystem/path.hpp>

namespace Slic3r { namespace GUI { namespace FilunaProtegido {

// O arquivo começa com a marca do projeto protegido.
bool cifrado(const boost::filesystem::path& arquivo);

// Caminho novo, na pasta do programa, para o 3MF aberto antes de cifrar ou depois de decifrar (quem usa apaga).
boost::filesystem::path temporario();

// Cifra `claro` (3MF) em `destino`. Vazio = deu certo; senão, o texto para o cliente.
std::string cifrar(const boost::filesystem::path& claro, const boost::filesystem::path& destino);

// Decifra `arquivo` num temporário (quem chama apaga). Caminho vazio = não deu; `erro` diz por quê ao cliente.
boost::filesystem::path decifrar(const boost::filesystem::path& arquivo, std::string& erro);

// A miniatura (PNG) guardada no cabeçalho; vazio quando não há.
std::string miniatura(const boost::filesystem::path& arquivo);

}}} // namespace Slic3r::GUI::FilunaProtegido
