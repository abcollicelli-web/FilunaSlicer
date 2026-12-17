#ifndef slic3r_GUI_FilunaIdioma_hpp_
#define slic3r_GUI_FilunaIdioma_hpp_

// Textos da Filuna em inglês (versão americana) e em espanhol (expansão §3.10). O texto original é o português; quando
// o idioma do programa (app_config "language") começa com "en", Filuna::tr() devolve a tradução de
// resources/web/filuna/i18n/en.json, e com "es", a de i18n/es.json (mesmo formato e mesmas chaves), os mesmos
// dicionários das telas web. Sem tradução, devolve o português. Os textos do Orca continuam no gettext (_L).

#include <initializer_list>
#include <string>

#include <wx/string.h>

namespace Slic3r { namespace Filuna {

// Idioma do programa começa com "en". Pode ser chamado de qualquer linha; a da tela atualiza o valor.
bool ingles();
// Idioma das telas Filuna: "pt", "en" ou "es" (mesma regra de ingles(): a linha da tela atualiza o valor).
std::string idioma();

// Frase inteira em português -> inglês ou espanhol (conforme idioma()). Texto com várias linhas é traduzido linha a linha.
std::string tr(const std::string& pt);
wxString    trw(const std::string& pt);
// Frase com valores: tr_valores("A impressora {0} parou na camada {1}", {nome, camada}). Os valores não são traduzidos.
std::string tr_valores(const std::string& modelo_pt, std::initializer_list<std::string> valores);
wxString    trw_valores(const std::string& modelo_pt, std::initializer_list<std::string> valores);

// Dicionário do idioma atual (en.json ou es.json, texto JSON), para a ponte das telas ("app.dicionario").
const std::string& dicionario_json();
// Roteiro injetado no começo de cada tela Filuna: diz o idioma e, em inglês ou espanhol, já traz o dicionário e o
// tradutor. Também traz window.FILUNA_LOCAL = {pais, regiao_windows, fuso_windows} (país escolhido no Filuna e região
// e fuso do Windows), que o login manda ao site como campos opcionais.
std::string roteiro_telas();

// Primeira abertura do programa: "en" se o Windows (idioma da interface ou, sem ele, a região) for inglês; "es_ES" se
// a interface do Windows for espanhol; senão "pt_BR".
std::string idioma_primeira_abertura();
// Região do Windows ("pt-br", "es-ar"...; minúsculas) e nome do fuso horário do Windows ("E. South America Standard
// Time"). Vazio fora do Windows ou quando o sistema não diz.
std::string regiao_windows();
std::string fuso_windows();
// A conta informou região e moeda (campo "regiao"/"moeda" de /conta ou /resumo). Guarda no app_config e, se o idioma
// foi escolhido sozinho na primeira abertura e não bate com a região (us -> inglês, br -> português), oferece trocar.
void regiao_da_conta(const std::string& regiao, const std::string& moeda);
// Moeda da conta: uma das 11 de FilunaPaises ("BRL", "USD", "EUR"...; sem moeda conhecida = real). Lê "filuna_moeda" e,
// se vazio, o nome antigo "filuna_conta_moeda". Quem já usava continua recebendo "USD" ou "BRL", como antes.
std::string moeda_da_conta();
// País escolhido na primeira abertura ou nas Configurações ("filuna_pais"): "BR", "AR"... Vazio = não escolhido.
std::string pais_escolhido();
// Símbolo da moeda da conta: "R$" e "$" como antes; nas moedas novas, o do país ("€", "S/", "Gs."...).
std::string simbolo_da_conta();
// Grava o país e a moeda dele ("filuna_pais" e "filuna_moeda") e apaga a cópia local da moeda das telas, para elas
// lerem a nova. País fora da lista: nada muda e devolve false.
bool escolher_pais(const std::string& pais);
// Troca o idioma do programa agora ("pt_BR", "es_ES" ou "en") e recria a janela. Igual ao que a região da conta já
// fazia. Devolve false se o idioma não carregou (o anterior volta).
bool aplicar_idioma(const std::string& language);
// O idioma atual foi escolhido sozinho (primeira abertura) e a região da conta ainda pode decidir.
bool idioma_automatico();

}} // namespace Slic3r::Filuna

#endif
