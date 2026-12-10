#pragma once
// Terminal do servidor (pedido do dono, 10/12/2026; visual aprovado na prévia "terminal moderno"). Só a conta do dono
// vê a tela (o site responde 404 para as outras). O SSH vai direto do PC à porta 22 do servidor, sem passar pelo site:
// o programa abre o ssh.exe do próprio Windows dentro de um console invisível (ConPTY) e a tela servidor.html desenha.
// - A chave deste PC fica na pasta do Filuna (filuna-servidor/chave), criada pelo ssh-keygen do Windows dentro do
//   próprio terminal: a senha da chave é o dono que digita, o programa nunca a vê.
// - O servidor é conferido pela chave fixa (known_hosts próprio, StrictHostKeyChecking=yes): outro servidor não entra.
#include <functional>
#include <string>

namespace Slic3r { namespace GUI { namespace FilunaTerminal {

struct Info
{
    bool        pronto{false};   // ssh.exe e ssh-keygen.exe encontrados e pasta preparada
    bool        tem_chave{false};
    std::string chave_publica;   // "ecdsa-sha2-nistp256 AAAA… comentário" (o que o site libera)
    std::string pasta;
    std::string erro;            // em português, para a tela
};

// Acha o OpenSSH do Windows, prepara a pasta e o known_hosts fixo. Não abre nada.
Info preparar();

using Saida = std::function<void(int id, const std::string& bytes)>;   // chamada fora da thread da janela
using Fim   = std::function<void(int id, int codigo)>;                 // idem

// modo "ssh": conecta ao servidor; modo "chave": cria a chave deste PC (ssh-keygen pergunta a senha no terminal).
// Devolve o número da sessão (>0) ou 0 com o erro preenchido.
int  abrir(const std::string& modo, int colunas, int linhas, Saida saida, Fim fim, std::string& erro);
void escrever(int id, const std::string& bytes);
void tamanho(int id, int colunas, int linhas);
void fechar(int id);
void fechar_todas();

}}} // namespace Slic3r::GUI::FilunaTerminal
