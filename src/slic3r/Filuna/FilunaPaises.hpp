#pragma once

// Filuna — países, moedas e idiomas (expansão internacional, §3.9/§3.10).
//
// Tabela única do lado C++ (a das telas web fica em resources/web/filuna/ponte.js, Filuna.paises()). Não depende de
// wxWidgets nem da ICU do sistema: o dinheiro é formatado por uma tabela com símbolo, separadores, casas decimais e
// posição do símbolo, copiada da saída de Intl.NumberFormat (Node 22, ICU 78) para cada país. O teste
// tests/slic3rutils/test_filuna_paises.cpp confere as duas.
//
// A moeda segue sempre o país; o idioma é livre (pt, es, en). Quem já usa o Filuna (real ou dólar, sem país escolhido)
// continua exatamente como antes: nada aqui é chamado nos caminhos antigos de BRL/USD.

#include <string>
#include <vector>

namespace Slic3r { namespace Filuna {

struct Pais
{
    std::string codigo;         // ISO 3166-1 alfa-2: "BR", "US", "PT"...
    std::string nome_pt;        // nome do país em português
    std::string nome_es;        // em espanhol
    std::string nome_en;        // em inglês
    std::string moeda;          // ISO 4217: "BRL", "USD", "EUR"...
    std::string idioma;         // idioma sugerido: "pt", "es" ou "en"
    std::string locale;         // locale BCP 47 usado no dinheiro, datas e números: "pt-BR", "es-AR"...
};

// Como o dinheiro aparece num locale (o mesmo resultado de Intl.NumberFormat(locale, {style: "currency"})).
struct FormatoMoeda
{
    std::string locale;         // "pt-BR"
    std::string moeda;          // "BRL"
    std::string simbolo;        // "R$"
    std::string milhar;         // separador de milhar (UTF-8; pode ser espaço inseparável)
    std::string decimal;        // separador decimal
    int         casas{2};       // casas decimais (CLP, COP e PYG: 0)
    bool        simbolo_antes{true};
    std::string entre;          // o que fica entre o símbolo e o número ("" ou espaço inseparável)
    int         agrupar_a_partir{4}; // dígitos mínimos para usar o separador de milhar (es-ES e pt-PT: 5)
};

// Os 23 países, na ordem da tela de primeira abertura.
const std::vector<Pais>& paises();
// País pelo código (maiúsculas ou minúsculas). nullptr se não for um dos 13.
const Pais* pais(const std::string& codigo);
// As 20 moedas aceitas: BRL USD EUR ARS BOB CLP COP PYG PEN UYU VES CAD GYD SRD AOA MZN CVE XOF STN XAF.
const std::vector<std::string>& moedas();
bool moeda_valida(const std::string& codigo);

// Formato do dinheiro: o do país quando ele usa essa moeda; senão o do primeiro país da lista que usa a moeda
// (BRL -> pt-BR, USD -> en-US, EUR -> pt-PT...). Moeda desconhecida = real.
const FormatoMoeda& formato(const std::string& moeda, const std::string& pais = std::string());
// "R$ 1.234,50", "1234,50 €", "$1.235" (CLP)... Negativo: "-" na frente de tudo.
std::string formatar_dinheiro(double valor, const std::string& moeda, const std::string& pais = std::string());
std::string simbolo_moeda(const std::string& moeda, const std::string& pais = std::string());

// Idioma da tela ("pt", "es", "en") -> valor de app_config "language" ("pt_BR", "es_ES", "en"). Outro = "".
std::string idioma_do_programa(const std::string& idioma);
// app_config "language" -> idioma das telas Filuna: "en..." = "en", "es..." = "es", o resto = "pt".
std::string idioma_das_telas(const std::string& language);

// Exemplo de preço de 1 kg de PLA na moeda (só ilustração na tela de primeira abertura e valor inicial das telas que
// pedem preço por kg nas moedas novas; não é cotação). Moeda desconhecida = 0.
double preco_exemplo_pla_kg(const std::string& moeda);

}} // namespace Slic3r::Filuna
