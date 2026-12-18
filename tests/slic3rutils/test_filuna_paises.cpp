// Países, moedas e idiomas da expansão (FilunaPaises): o dinheiro formatado em C++ tem de sair igual ao das telas
// (Intl.NumberFormat no Node 22 / ICU 78, de onde vieram os textos esperados abaixo).
#include <catch2/catch_test_macros.hpp>

#include "slic3r/Filuna/FilunaPaises.hpp"

#include <set>
#include <string>

using namespace Slic3r::Filuna;

namespace {

struct Caso
{
    const char* pais;
    const char* moeda;
    double      valor;
    const char* esperado;
};

// Gerado com: new Intl.NumberFormat(locale, {style: "currency", currency}).format(valor)
const Caso CASOS[] = {
    {"BR", "BRL", 0, "R$\xC2""\xA0""0,00"},
    {"BR", "BRL", 5, "R$\xC2""\xA0""5,00"},
    {"BR", "BRL", 12.5, "R$\xC2""\xA0""12,50"},
    {"BR", "BRL", 999.99, "R$\xC2""\xA0""999,99"},
    {"BR", "BRL", 1234.5, "R$\xC2""\xA0""1.234,50"},
    {"BR", "BRL", 1234567.891, "R$\xC2""\xA0""1.234.567,89"},
    {"US", "USD", 0, "$0.00"},
    {"US", "USD", 5, "$5.00"},
    {"US", "USD", 12.5, "$12.50"},
    {"US", "USD", 999.99, "$999.99"},
    {"US", "USD", 1234.5, "$1,234.50"},
    {"US", "USD", 1234567.891, "$1,234,567.89"},
    {"PT", "EUR", 0, "0,00\xC2""\xA0""\xE2""\x82""\xAC"},
    {"PT", "EUR", 5, "5,00\xC2""\xA0""\xE2""\x82""\xAC"},
    {"PT", "EUR", 12.5, "12,50\xC2""\xA0""\xE2""\x82""\xAC"},
    {"PT", "EUR", 999.99, "999,99\xC2""\xA0""\xE2""\x82""\xAC"},
    {"PT", "EUR", 1234.5, "1234,50\xC2""\xA0""\xE2""\x82""\xAC"},
    {"PT", "EUR", 1234567.891, "1\xC2""\xA0""234\xC2""\xA0""567,89\xC2""\xA0""\xE2""\x82""\xAC"},
    {"ES", "EUR", 0, "0,00\xC2""\xA0""\xE2""\x82""\xAC"},
    {"ES", "EUR", 5, "5,00\xC2""\xA0""\xE2""\x82""\xAC"},
    {"ES", "EUR", 12.5, "12,50\xC2""\xA0""\xE2""\x82""\xAC"},
    {"ES", "EUR", 999.99, "999,99\xC2""\xA0""\xE2""\x82""\xAC"},
    {"ES", "EUR", 1234.5, "1234,50\xC2""\xA0""\xE2""\x82""\xAC"},
    {"ES", "EUR", 1234567.891, "1.234.567,89\xC2""\xA0""\xE2""\x82""\xAC"},
    {"AR", "ARS", 0, "$\xC2""\xA0""0,00"},
    {"AR", "ARS", 5, "$\xC2""\xA0""5,00"},
    {"AR", "ARS", 12.5, "$\xC2""\xA0""12,50"},
    {"AR", "ARS", 999.99, "$\xC2""\xA0""999,99"},
    {"AR", "ARS", 1234.5, "$\xC2""\xA0""1.234,50"},
    {"AR", "ARS", 1234567.891, "$\xC2""\xA0""1.234.567,89"},
    {"BO", "BOB", 0, "Bs\xC2""\xA0""0,00"},
    {"BO", "BOB", 5, "Bs\xC2""\xA0""5,00"},
    {"BO", "BOB", 12.5, "Bs\xC2""\xA0""12,50"},
    {"BO", "BOB", 999.99, "Bs\xC2""\xA0""999,99"},
    {"BO", "BOB", 1234.5, "Bs\xC2""\xA0""1.234,50"},
    {"BO", "BOB", 1234567.891, "Bs\xC2""\xA0""1.234.567,89"},
    {"CL", "CLP", 0, "$0"},
    {"CL", "CLP", 5, "$5"},
    {"CL", "CLP", 12.5, "$13"},
    {"CL", "CLP", 999.99, "$1.000"},
    {"CL", "CLP", 1234.5, "$1.235"},
    {"CL", "CLP", 1234567.891, "$1.234.568"},
    {"CO", "COP", 0, "$\xC2""\xA0""0"},
    {"CO", "COP", 5, "$\xC2""\xA0""5"},
    {"CO", "COP", 12.5, "$\xC2""\xA0""13"},
    {"CO", "COP", 999.99, "$\xC2""\xA0""1.000"},
    {"CO", "COP", 1234.5, "$\xC2""\xA0""1.235"},
    {"CO", "COP", 1234567.891, "$\xC2""\xA0""1.234.568"},
    {"EC", "USD", 0, "$0,00"},
    {"EC", "USD", 5, "$5,00"},
    {"EC", "USD", 12.5, "$12,50"},
    {"EC", "USD", 999.99, "$999,99"},
    {"EC", "USD", 1234.5, "$1.234,50"},
    {"EC", "USD", 1234567.891, "$1.234.567,89"},
    {"PY", "PYG", 0, "Gs.\xC2""\xA0""0"},
    {"PY", "PYG", 5, "Gs.\xC2""\xA0""5"},
    {"PY", "PYG", 12.5, "Gs.\xC2""\xA0""13"},
    {"PY", "PYG", 999.99, "Gs.\xC2""\xA0""1.000"},
    {"PY", "PYG", 1234.5, "Gs.\xC2""\xA0""1.235"},
    {"PY", "PYG", 1234567.891, "Gs.\xC2""\xA0""1.234.568"},
    {"PE", "PEN", 0, "S/\xC2""\xA0""0.00"},
    {"PE", "PEN", 5, "S/\xC2""\xA0""5.00"},
    {"PE", "PEN", 12.5, "S/\xC2""\xA0""12.50"},
    {"PE", "PEN", 999.99, "S/\xC2""\xA0""999.99"},
    {"PE", "PEN", 1234.5, "S/\xC2""\xA0""1,234.50"},
    {"PE", "PEN", 1234567.891, "S/\xC2""\xA0""1,234,567.89"},
    {"UY", "UYU", 0, "$\xC2""\xA0""0,00"},
    {"UY", "UYU", 5, "$\xC2""\xA0""5,00"},
    {"UY", "UYU", 12.5, "$\xC2""\xA0""12,50"},
    {"UY", "UYU", 999.99, "$\xC2""\xA0""999,99"},
    {"UY", "UYU", 1234.5, "$\xC2""\xA0""1.234,50"},
    {"UY", "UYU", 1234567.891, "$\xC2""\xA0""1.234.567,89"},
    {"VE", "VES", 0, "Bs.S\xC2""\xA0""0,00"},
    {"VE", "VES", 5, "Bs.S\xC2""\xA0""5,00"},
    {"VE", "VES", 12.5, "Bs.S\xC2""\xA0""12,50"},
    {"VE", "VES", 999.99, "Bs.S\xC2""\xA0""999,99"},
    {"VE", "VES", 1234.5, "Bs.S\xC2""\xA0""1.234,50"},
    {"VE", "VES", 1234567.891, "Bs.S\xC2""\xA0""1.234.567,89"},
    // 17/12/2026: Canadá, resto da América do Sul e países de língua portuguesa
    {"CA", "CAD", 0, "$0.00"},
    {"CA", "CAD", 5, "$5.00"},
    {"CA", "CAD", 12.5, "$12.50"},
    {"CA", "CAD", 999.99, "$999.99"},
    {"CA", "CAD", 1234.5, "$1,234.50"},
    {"CA", "CAD", 1234567.891, "$1,234,567.89"},
    {"GY", "GYD", 0, "$0.00"},
    {"GY", "GYD", 5, "$5.00"},
    {"GY", "GYD", 12.5, "$12.50"},
    {"GY", "GYD", 999.99, "$999.99"},
    {"GY", "GYD", 1234.5, "$1,234.50"},
    {"GY", "GYD", 1234567.891, "$1,234,567.89"},
    {"SR", "SRD", 0, "$\xC2""\xA0""0,00"},
    {"SR", "SRD", 5, "$\xC2""\xA0""5,00"},
    {"SR", "SRD", 12.5, "$\xC2""\xA0""12,50"},
    {"SR", "SRD", 999.99, "$\xC2""\xA0""999,99"},
    {"SR", "SRD", 1234.5, "$\xC2""\xA0""1.234,50"},
    {"SR", "SRD", 1234567.891, "$\xC2""\xA0""1.234.567,89"},
    {"AO", "AOA", 0, "0,00\xC2""\xA0""Kz"},
    {"AO", "AOA", 5, "5,00\xC2""\xA0""Kz"},
    {"AO", "AOA", 12.5, "12,50\xC2""\xA0""Kz"},
    {"AO", "AOA", 999.99, "999,99\xC2""\xA0""Kz"},
    {"AO", "AOA", 1234.5, "1\xC2""\xA0""234,50\xC2""\xA0""Kz"},
    {"AO", "AOA", 1234567.891, "1\xC2""\xA0""234\xC2""\xA0""567,89\xC2""\xA0""Kz"},
    {"MZ", "MZN", 0, "0,00\xC2""\xA0""MTn"},
    {"MZ", "MZN", 5, "5,00\xC2""\xA0""MTn"},
    {"MZ", "MZN", 12.5, "12,50\xC2""\xA0""MTn"},
    {"MZ", "MZN", 999.99, "999,99\xC2""\xA0""MTn"},
    {"MZ", "MZN", 1234.5, "1234,50\xC2""\xA0""MTn"},
    {"MZ", "MZN", 1234567.891, "1\xC2""\xA0""234\xC2""\xA0""567,89\xC2""\xA0""MTn"},
    {"CV", "CVE", 0, "0,00\xC2""\xA0""CVE"},
    {"CV", "CVE", 5, "5,00\xC2""\xA0""CVE"},
    {"CV", "CVE", 12.5, "12,50\xC2""\xA0""CVE"},
    {"CV", "CVE", 999.99, "999,99\xC2""\xA0""CVE"},
    {"CV", "CVE", 1234.5, "1234,50\xC2""\xA0""CVE"},
    {"CV", "CVE", 1234567.891, "1\xC2""\xA0""234\xC2""\xA0""567,89\xC2""\xA0""CVE"},
    {"GW", "XOF", 0, "0\xC2""\xA0""F\xE2""\x80""\xAF""CFA"},
    {"GW", "XOF", 5, "5\xC2""\xA0""F\xE2""\x80""\xAF""CFA"},
    {"GW", "XOF", 12.5, "13\xC2""\xA0""F\xE2""\x80""\xAF""CFA"},
    {"GW", "XOF", 999.99, "1000\xC2""\xA0""F\xE2""\x80""\xAF""CFA"},
    {"GW", "XOF", 1234.5, "1235\xC2""\xA0""F\xE2""\x80""\xAF""CFA"},
    {"GW", "XOF", 1234567.891, "1\xC2""\xA0""234\xC2""\xA0""568\xC2""\xA0""F\xE2""\x80""\xAF""CFA"},
    {"ST", "STN", 0, "0,00\xC2""\xA0""Db"},
    {"ST", "STN", 5, "5,00\xC2""\xA0""Db"},
    {"ST", "STN", 12.5, "12,50\xC2""\xA0""Db"},
    {"ST", "STN", 999.99, "999,99\xC2""\xA0""Db"},
    {"ST", "STN", 1234.5, "1234,50\xC2""\xA0""Db"},
    {"ST", "STN", 1234567.891, "1\xC2""\xA0""234\xC2""\xA0""567,89\xC2""\xA0""Db"},
    {"TL", "USD", 0, "0,00\xC2""\xA0""US$"},
    {"TL", "USD", 5, "5,00\xC2""\xA0""US$"},
    {"TL", "USD", 12.5, "12,50\xC2""\xA0""US$"},
    {"TL", "USD", 999.99, "999,99\xC2""\xA0""US$"},
    {"TL", "USD", 1234.5, "1234,50\xC2""\xA0""US$"},
    {"TL", "USD", 1234567.891, "1\xC2""\xA0""234\xC2""\xA0""567,89\xC2""\xA0""US$"},
    {"GQ", "XAF", 0, "FCFA\xC2""\xA0""0"},
    {"GQ", "XAF", 5, "FCFA\xC2""\xA0""5"},
    {"GQ", "XAF", 12.5, "FCFA\xC2""\xA0""13"},
    {"GQ", "XAF", 999.99, "FCFA\xC2""\xA0""1000"},
    {"GQ", "XAF", 1234.5, "FCFA\xC2""\xA0""1235"},
    {"GQ", "XAF", 1234567.891, "FCFA\xC2""\xA0""1.234.568"},
    // 18/12/2026: países do euro (saída do Intl no Node 22)
    {"IT", "EUR", 1234.5, "1234,50\xC2""\xA0""\xE2\x82\xAC"},
    {"IT", "EUR", 12345.5, "12.345,50\xC2""\xA0""\xE2\x82\xAC"},
    {"FR", "EUR", 1234.5, "1\xE2\x80\xAF""234,50\xC2""\xA0""\xE2\x82\xAC"},
    {"DE", "EUR", 1234.5, "1.234,50\xC2""\xA0""\xE2\x82\xAC"},
    {"IE", "EUR", 1234.5, "\xE2\x82\xAC""1,234.50"},
    {"NL", "EUR", 1234.5, "\xE2\x82\xAC""\xC2""\xA0""1.234,50"},
};

} // namespace

// Nomes dos testes só em ASCII: no Windows o ctest passa o nome para o Catch2 com acento estragado e o teste não roda.
TEST_CASE("Filuna: dinheiro de cada pais igual ao Intl das telas", "[Filuna][Paises]")
{
    for (const Caso& c : CASOS) {
        INFO(c.pais << " " << c.moeda << " " << c.valor);
        CHECK(formatar_dinheiro(c.valor, c.moeda, c.pais) == c.esperado);
    }
}

TEST_CASE("Filuna: 31 paises, 20 moedas, moeda segue o pais", "[Filuna][Paises]")
{
    REQUIRE(paises().size() == 31);
    REQUIRE(moedas().size() == 20);
    std::set<std::string> usadas;
    for (const Pais& p : paises()) {
        CHECK(moeda_valida(p.moeda));
        CHECK((p.idioma == "pt" || p.idioma == "es" || p.idioma == "en"));
        CHECK(formato(p.moeda, p.codigo).locale == p.locale);
        CHECK(preco_exemplo_pla_kg(p.moeda) > 0.);
        usadas.insert(p.moeda);
    }
    CHECK(usadas.size() == 20);
    CHECK(pais("br") != nullptr);
    CHECK(pais("MX") == nullptr);
    CHECK_FALSE(moeda_valida("MXN"));
    CHECK(moeda_valida("eur"));
}

TEST_CASE("Filuna: moeda sem pais usa o primeiro pais dela; desconhecida = real", "[Filuna][Paises]")
{
    CHECK(formato("USD").locale == "en-US");
    CHECK(formato("USD", "EC").locale == "es-EC");
    CHECK(formato("USD", "BR").locale == "en-US"); // país de outra moeda não muda o formato
    CHECK(formato("EUR").locale == "pt-PT");
    CHECK(formato("EUR", "ES").locale == "es-ES");
    CHECK(formato("XYZ").moeda == "BRL");
    CHECK(simbolo_moeda("PYG") == "Gs.");
    CHECK(formatar_dinheiro(-3., "USD") == "-$3.00");
    CHECK(formatar_dinheiro(-0.001, "USD") == "$0.00");
}

TEST_CASE("Filuna: idioma das telas e do programa", "[Filuna][Paises]")
{
    CHECK(idioma_do_programa("pt") == "pt_BR");
    CHECK(idioma_do_programa("es") == "es_ES");
    CHECK(idioma_do_programa("en") == "en");
    CHECK(idioma_do_programa("fr").empty());
    CHECK(idioma_das_telas("pt_BR") == "pt");
    CHECK(idioma_das_telas("en_US") == "en");
    CHECK(idioma_das_telas("es_ES") == "es");
    CHECK(idioma_das_telas("") == "pt");
}
