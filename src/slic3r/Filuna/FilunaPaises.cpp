#include "FilunaPaises.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace Slic3r { namespace Filuna {

namespace {

// Espaço inseparável (U+00A0) em UTF-8: o Intl usa entre o símbolo e o número e, em pt-PT, como separador de milhar.
const char* const NBSP = "\xC2\xA0";

std::string maiusculas(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

// Copiado da saída de Intl.NumberFormat(locale, {style: "currency", currency}) no Node 22 (ICU 78).
const std::vector<FormatoMoeda>& formatos()
{
    static const std::vector<FormatoMoeda> f{
        {"pt-BR", "BRL", "R$", ".", ",", 2, true, NBSP, 4},
        {"en-US", "USD", "$", ",", ".", 2, true, "", 4},
        {"pt-PT", "EUR", "\xE2\x82\xAC", NBSP, ",", 2, false, NBSP, 5},
        {"es-ES", "EUR", "\xE2\x82\xAC", ".", ",", 2, false, NBSP, 5},
        {"es-AR", "ARS", "$", ".", ",", 2, true, NBSP, 4},
        {"es-BO", "BOB", "Bs", ".", ",", 2, true, NBSP, 4},
        {"es-CL", "CLP", "$", ".", ",", 0, true, "", 4},
        {"es-CO", "COP", "$", ".", ",", 0, true, NBSP, 4},
        {"es-EC", "USD", "$", ".", ",", 2, true, "", 4},
        {"es-PY", "PYG", "Gs.", ".", ",", 0, true, NBSP, 4},
        {"es-PE", "PEN", "S/", ",", ".", 2, true, NBSP, 4},
        {"es-UY", "UYU", "$", ".", ",", 2, true, NBSP, 4},
        {"es-VE", "VES", "Bs.S", ".", ",", 2, true, NBSP, 4},
        // 17/12/2026: Canadá, países de língua portuguesa e o resto da América do Sul (Node 22, ICU 78)
        {"en-CA", "CAD", "$", ",", ".", 2, true, "", 4},
        {"pt-AO", "AOA", "Kz", NBSP, ",", 2, false, NBSP, 4},
        {"pt-MZ", "MZN", "MTn", NBSP, ",", 2, false, NBSP, 5},
        {"pt-PT", "CVE", "CVE", NBSP, ",", 2, false, NBSP, 5}, // Cabo Verde: pt-CV no Intl põe o cifrão no lugar da vírgula
        {"pt-GW", "XOF", "F\xE2\x80\xAF" "CFA", NBSP, ",", 0, false, NBSP, 5},
        {"pt-ST", "STN", "Db", NBSP, ",", 2, false, NBSP, 5},
        {"pt-TL", "USD", "US$", NBSP, ",", 2, false, NBSP, 5},
        {"es-GQ", "XAF", "FCFA", ".", ",", 0, true, NBSP, 5},
        {"en-GY", "GYD", "$", ",", ".", 2, true, "", 4},
        {"nl-SR", "SRD", "$", ".", ",", 2, true, NBSP, 4},
        // 18/12/2026 (Anderson): países do euro onde moram clientes brasileiros (Itália e vizinhos)
        {"it-IT", "EUR", "\xE2\x82\xAC", ".", ",", 2, false, NBSP, 5},
        {"fr-FR", "EUR", "\xE2\x82\xAC", "\xE2\x80\xAF", ",", 2, false, NBSP, 4},
        {"de-DE", "EUR", "\xE2\x82\xAC", ".", ",", 2, false, NBSP, 4},
        {"en-IE", "EUR", "\xE2\x82\xAC", ",", ".", 2, true, "", 4},
        {"nl-BE", "EUR", "\xE2\x82\xAC", ".", ",", 2, true, NBSP, 4},
        {"nl-NL", "EUR", "\xE2\x82\xAC", ".", ",", 2, true, NBSP, 4},
        {"de-AT", "EUR", "\xE2\x82\xAC", ".", ",", 2, true, NBSP, 4},
        {"fr-LU", "EUR", "\xE2\x82\xAC", ".", ",", 2, false, NBSP, 4},
    };
    return f;
}

const FormatoMoeda* formato_do_locale(const std::string& locale, const std::string& moeda)
{
    for (const FormatoMoeda& f : formatos())
        if (f.locale == locale && f.moeda == moeda)
            return &f;
    return nullptr;
}

} // namespace

const std::vector<Pais>& paises()
{
    static const std::vector<Pais> p{
        {"BR", "Brasil", "Brasil", "Brazil", "BRL", "pt", "pt-BR"},
        {"US", "Estados Unidos", "Estados Unidos", "United States", "USD", "en", "en-US"},
        {"PT", "Portugal", "Portugal", "Portugal", "EUR", "pt", "pt-PT"},
        {"ES", "Espanha", "España", "Spain", "EUR", "es", "es-ES"},
        {"AR", "Argentina", "Argentina", "Argentina", "ARS", "es", "es-AR"},
        {"BO", "Bolívia", "Bolivia", "Bolivia", "BOB", "es", "es-BO"},
        {"CL", "Chile", "Chile", "Chile", "CLP", "es", "es-CL"},
        {"CO", "Colômbia", "Colombia", "Colombia", "COP", "es", "es-CO"},
        {"EC", "Equador", "Ecuador", "Ecuador", "USD", "es", "es-EC"},
        {"PY", "Paraguai", "Paraguay", "Paraguay", "PYG", "es", "es-PY"},
        {"PE", "Peru", "Perú", "Peru", "PEN", "es", "es-PE"},
        {"UY", "Uruguai", "Uruguay", "Uruguay", "UYU", "es", "es-UY"},
        {"VE", "Venezuela", "Venezuela", "Venezuela", "VES", "es", "es-VE"},
        // 17/12/2026 (Anderson): EUA, Canadá, países de língua portuguesa, América do Sul e Portugal e Espanha na Europa
        {"CA", "Canadá", "Canadá", "Canada", "CAD", "en", "en-CA"},
        {"GY", "Guiana", "Guyana", "Guyana", "GYD", "en", "en-GY"},
        {"SR", "Suriname", "Surinam", "Suriname", "SRD", "en", "nl-SR"},
        {"AO", "Angola", "Angola", "Angola", "AOA", "pt", "pt-AO"},
        {"MZ", "Moçambique", "Mozambique", "Mozambique", "MZN", "pt", "pt-MZ"},
        {"CV", "Cabo Verde", "Cabo Verde", "Cape Verde", "CVE", "pt", "pt-PT"},
        {"GW", "Guiné-Bissau", "Guinea-Bisáu", "Guinea-Bissau", "XOF", "pt", "pt-GW"},
        {"ST", "São Tomé e Príncipe", "Santo Tomé y Príncipe", "São Tomé and Príncipe", "STN", "pt", "pt-ST"},
        {"TL", "Timor-Leste", "Timor Oriental", "Timor-Leste", "USD", "pt", "pt-TL"},
        {"GQ", "Guiné Equatorial", "Guinea Ecuatorial", "Equatorial Guinea", "XAF", "es", "es-GQ"},
        // 18/12/2026 (Anderson): países do euro (ele mora na Itália; não aparecia)
        {"IT", "Itália", "Italia", "Italy", "EUR", "en", "it-IT"},
        {"FR", "França", "Francia", "France", "EUR", "en", "fr-FR"},
        {"DE", "Alemanha", "Alemania", "Germany", "EUR", "en", "de-DE"},
        {"IE", "Irlanda", "Irlanda", "Ireland", "EUR", "en", "en-IE"},
        {"BE", "Bélgica", "Bélgica", "Belgium", "EUR", "en", "nl-BE"},
        {"NL", "Países Baixos", "Países Bajos", "Netherlands", "EUR", "en", "nl-NL"},
        {"AT", "Áustria", "Austria", "Austria", "EUR", "en", "de-AT"},
        {"LU", "Luxemburgo", "Luxemburgo", "Luxembourg", "EUR", "en", "fr-LU"},
    };
    return p;
}

const Pais* pais(const std::string& codigo)
{
    const std::string c = maiusculas(codigo);
    for (const Pais& p : paises())
        if (p.codigo == c)
            return &p;
    return nullptr;
}

const std::vector<std::string>& moedas()
{
    static const std::vector<std::string> m{"BRL", "USD", "EUR", "ARS", "BOB", "CLP", "COP", "PYG", "PEN", "UYU", "VES",
                                            "CAD", "GYD", "SRD", "AOA", "MZN", "CVE", "XOF", "STN", "XAF"};
    return m;
}

bool moeda_valida(const std::string& codigo)
{
    const std::string c = maiusculas(codigo);
    const auto&       m = moedas();
    return std::find(m.begin(), m.end(), c) != m.end();
}

const FormatoMoeda& formato(const std::string& moeda, const std::string& codigo_pais)
{
    const std::string m = maiusculas(moeda);
    if (const Pais* p = pais(codigo_pais); p != nullptr && p->moeda == m)
        if (const FormatoMoeda* f = formato_do_locale(p->locale, m))
            return *f;
    for (const Pais& p : paises())
        if (p.moeda == m)
            if (const FormatoMoeda* f = formato_do_locale(p.locale, m))
                return *f;
    return formatos().front(); // real
}

std::string formatar_dinheiro(double valor, const std::string& moeda, const std::string& codigo_pais)
{
    const FormatoMoeda& f = formato(moeda, codigo_pais);
    if (!std::isfinite(valor))
        valor = 0.;
    const bool negativo = valor < 0.;
    // Arredonda como o Intl (meio para longe do zero) na quantidade de casas da moeda.
    std::int64_t escala = 1;
    for (int i = 0; i < f.casas; ++i)
        escala *= 10;
    const std::int64_t total  = std::llround(std::fabs(valor) * static_cast<double>(escala));
    const std::int64_t inteiro = total / escala, fracao = total % escala;
    if (negativo && total == 0)
        return formatar_dinheiro(0., moeda, codigo_pais);

    const std::string digitos = std::to_string(inteiro);
    std::string       numero;
    if (static_cast<int>(digitos.size()) >= f.agrupar_a_partir) {
        const size_t primeiro = digitos.size() % 3 == 0 ? 3 : digitos.size() % 3;
        numero                = digitos.substr(0, primeiro);
        for (size_t i = primeiro; i < digitos.size(); i += 3)
            numero += f.milhar + digitos.substr(i, 3);
    } else
        numero = digitos;
    if (f.casas > 0) {
        std::string frac = std::to_string(fracao);
        frac.insert(0, static_cast<size_t>(f.casas) - frac.size(), '0');
        numero += f.decimal + frac;
    }
    const std::string texto = f.simbolo_antes ? f.simbolo + f.entre + numero : numero + f.entre + f.simbolo;
    return negativo ? "-" + texto : texto;
}

std::string simbolo_moeda(const std::string& moeda, const std::string& codigo_pais) { return formato(moeda, codigo_pais).simbolo; }

std::string idioma_do_programa(const std::string& idioma)
{
    if (idioma == "pt")
        return "pt_BR";
    if (idioma == "es")
        return "es_ES";
    if (idioma == "en")
        return "en";
    return std::string();
}

std::string idioma_das_telas(const std::string& language)
{
    if (language.rfind("en", 0) == 0)
        return "en";
    if (language.rfind("es", 0) == 0)
        return "es";
    return "pt";
}

double preco_exemplo_pla_kg(const std::string& moeda)
{
    // Valores ilustrativos de 1 kg de PLA comum (dezembro de 2026), arredondados. Não são cotação nem vêm do site:
    // servem para a tela de primeira abertura mostrar como o preço aparece e como valor inicial nas moedas novas.
    const std::string m = maiusculas(moeda);
    struct Exemplo { const char* moeda; double valor; };
    static const Exemplo exemplos[] = {{"BRL", 120.}, {"USD", 25.},   {"EUR", 22.},     {"ARS", 28000.}, {"BOB", 190.}, {"CLP", 19000.},
                                       {"COP", 95000.}, {"PYG", 180000.}, {"PEN", 85.}, {"UYU", 1000.}, {"VES", 15000.},
                                       {"CAD", 32.}, {"GYD", 6000.}, {"SRD", 1000.}, {"AOA", 25000.}, {"MZN", 1800.}, {"CVE", 2800.},
                                       {"XOF", 17000.}, {"STN", 650.}, {"XAF", 17000.}};
    for (const Exemplo& e : exemplos)
        if (m == e.moeda)
            return e.valor;
    return 0.;
}

}} // namespace Slic3r::Filuna
