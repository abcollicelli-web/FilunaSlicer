// 2.5.121: cabeça de reserva da vigia no programa e opção "Gravar timelapse" no envio.
// Documentação: FILUNA/VIGIA-RESERVA-E-TIMELAPSE.md
#include <catch2/catch_test_macros.hpp>

#include "slic3r/Filuna/FilunaCameraIAModelo.hpp"
#include "slic3r/Filuna/FilunaEnvioOpcoes.hpp"

#include <boost/filesystem/path.hpp>
#include <boost/nowide/fstream.hpp>

#include <nlohmann/json.hpp>

#include <sstream>
#include <string>

namespace M = Slic3r::Filuna::CameraIAModelo;
using nlohmann::json;

namespace {

// Par Ed25519 gerado só para o teste (a chave privada não fica guardada). Os documentos são o texto exato assinado.
const std::string PUB_TESTE = "fc7c722531760a750edeb67a46f78e0b2c77654782dc9a891a9b86eaa62a6947";
const std::string DOC_1     = R"({"tipo":"camera_ia_modelo","versao":"1.0.0","classes":["ok","espaguete"],"dimensao":2,"pesos":[[1,0],[0,1]],"vies":[0,0],"media":[0,0],"desvio":[1,1]})";
const std::string SIG_1     = "VK5C2OJGuf9jJS+/sJpPTySDe0MijI2/aeX5rZK+1q2fOEOhf1udq7GhqrNI1OrdyX4HZ+mOIZryJ0CKbk+QCQ==";
const std::string DOC_2     = R"({"tipo":"camera_ia_modelo","versao":"2.0.0","classes":["ok","espaguete"],"dimensao":2,"pesos":[[1,0],[0,1]],"vies":[0,0],"media":[0,0],"desvio":[1,1]})";
const std::string SIG_2     = "orWe/ThmTpSPbXRQPaYVcNF2E2sebc2yAAOX7/qFO2ZXq82hWvaEAEQ8bFbzGd+6VrQtl1AfEhajHDoFkSQ2Cw==";
// assinada, mas não é cabeça válida (a primeira classe precisa ser "ok")
const std::string DOC_RUIM  = R"({"tipo":"camera_ia_modelo","versao":"3.0.0","classes":["espaguete","ok"],"dimensao":2,"pesos":[[1,0],[0,1]],"vies":[0,0],"media":[0,0],"desvio":[1,1]})";
const std::string SIG_RUIM  = "5U+d3K4X1DjRF0zvMKkaQZBrIhzFlVh7VK2WZ14U6kNXkDuNZwNwvE6NAMCqNOV05MeDG8lYLVXzBQiAr0KbCw==";

std::string pacote(const std::string& doc, const std::string& sig) { return json{{"documento", doc}, {"assinatura", sig}}.dump(); }

std::string ler(const boost::filesystem::path& p)
{
    boost::nowide::ifstream f(p.string(), std::ios::binary);
    std::stringstream       ss;
    ss << f.rdbuf();
    return ss.str();
}

} // namespace

TEST_CASE("Vigia: a cabeca que vem no programa tem a assinatura da Filuna e serve", "[FilunaVigia]")
{
    // PROFILES_DIR = <repo>/resources/profiles; a cabeça de reserva fica em <repo>/resources/web/filuna/ia
    const auto arquivo = boost::filesystem::path(PROFILES_DIR).parent_path() / "web" / "filuna" / "ia" / "modelo.assinado.json";
    const std::string texto = ler(arquivo);
    REQUIRE_FALSE(texto.empty());
    const json m = M::conferir(texto); // com a chave fixa do programa
    REQUIRE_FALSE(m.is_null());
    CHECK(m["classes"][0] == "ok");
    CHECK(m.value("dimensao", 0) == 1280);
    // sem nada baixado do servidor, a vigia usa a do programa
    const json escolhida = M::escolher(texto, std::string());
    REQUIRE_FALSE(escolhida.is_null());
    CHECK(escolhida["origem"] == "programa");
}

TEST_CASE("Vigia: cabeca sem assinatura valida nunca e aceita", "[FilunaVigia]")
{
    CHECK_FALSE(M::conferir(pacote(DOC_1, SIG_1), PUB_TESTE).is_null());
    CHECK(M::conferir(pacote(DOC_1, SIG_2), PUB_TESTE).is_null());                 // assinatura de outro documento
    CHECK(M::conferir(pacote(DOC_1 + " ", SIG_1), PUB_TESTE).is_null());           // um byte a mais
    CHECK(M::conferir(pacote(DOC_1, ""), PUB_TESTE).is_null());                    // sem assinatura
    CHECK(M::conferir(json{{"documento", DOC_1}}.dump(), PUB_TESTE).is_null());    // campo faltando
    CHECK(M::conferir(DOC_1, PUB_TESTE).is_null());                                // documento solto, fora do pacote
    CHECK(M::conferir(pacote(DOC_1, SIG_1)).is_null());                            // assinada com outra chave que não a da Filuna
    CHECK(M::conferir(pacote(DOC_RUIM, SIG_RUIM), PUB_TESTE).is_null());           // assinada, mas cabeça inválida
    CHECK(M::conferir("", PUB_TESTE).is_null());
}

TEST_CASE("Vigia: prefere a do servidor so quando e valida e mais nova", "[FilunaVigia]")
{
    const std::string prog1 = pacote(DOC_1, SIG_1), srv2 = pacote(DOC_2, SIG_2);

    json r = M::escolher(prog1, srv2, PUB_TESTE); // servidor mais novo
    CHECK(r["origem"] == "servidor");
    CHECK(r["versao"] == "2.0.0");

    r = M::escolher(pacote(DOC_2, SIG_2), pacote(DOC_1, SIG_1), PUB_TESTE); // servidor mais velho: fica a do programa
    CHECK(r["origem"] == "programa");
    CHECK(r["versao"] == "2.0.0");

    r = M::escolher(prog1, prog1, PUB_TESTE); // mesma versão: a do programa
    CHECK(r["origem"] == "programa");

    r = M::escolher(prog1, pacote(DOC_2, SIG_1), PUB_TESTE); // servidor mais novo mas com assinatura errada
    CHECK(r["origem"] == "programa");
    CHECK(r["versao"] == "1.0.0");

    r = M::escolher(prog1, "nao e json", PUB_TESTE); // arquivo do servidor estragado
    CHECK(r["origem"] == "programa");

    r = M::escolher(std::string(), srv2, PUB_TESTE); // programa sem reserva (como até a 2.5.120)
    CHECK(r["origem"] == "servidor");

    r = M::escolher(pacote(DOC_1, SIG_2), std::string(), PUB_TESTE); // reserva adulterada e nada baixado: vigia parada
    CHECK(r.is_null());

    CHECK(M::mais_novo(json{{"versao", "1.0.1"}}, json{{"versao", "1.0.0"}}));
    CHECK_FALSE(M::mais_novo(json(), json{{"versao", "1.0.0"}}));
    CHECK(M::mais_novo(json{{"versao", "1.0.0"}}, json()));
}

TEST_CASE("Timelapse: so marcas que sabem pedir mostram a opcao", "[FilunaTimelapse]")
{
    namespace E = Slic3r::Filuna::Envio;
    for (const char* a : {"filuna_bambu_lan", "filuna_anycubic_lan", "filuna_elegoo_cc2", "filuna_elegoo_sdcp", "filuna_flashforge_lan"})
        CHECK(E::agente_grava_timelapse(a));
    for (const char* a : {"filuna_prusalink", "orca", "bbl", "moonraker", ""})
        CHECK_FALSE(E::agente_grava_timelapse(a));
}

TEST_CASE("Timelapse: so vai true quando o cliente marca", "[FilunaTimelapse]")
{
    namespace E = Slic3r::Filuna::Envio;
    CHECK_FALSE(E::pedir_timelapse("filuna_bambu_lan", false)); // padrão: desmarcada, igual a antes
    CHECK(E::pedir_timelapse("filuna_bambu_lan", true));
    CHECK(E::pedir_timelapse("filuna_flashforge_lan", true));
    CHECK_FALSE(E::pedir_timelapse("filuna_prusalink", true)); // marca sem suporte nunca pede
}
