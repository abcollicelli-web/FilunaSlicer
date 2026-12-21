#include "FilunaChaves.hpp"

#include "FilunaPanel.hpp"
#include "FilunaPerfisFabricante.hpp"
#include "FilunaCameraIA.hpp"
#include "GUI_App.hpp"
#include "libslic3r/AppConfig.hpp"
#include "slic3r/Utils/Http.hpp"

#include <atomic>
#include <ctime>
#include <functional>
#include <thread>

#include <boost/log/trivial.hpp>

namespace Slic3r { namespace GUI { namespace FilunaChaves {

using json = nlohmann::json;

namespace {

// Só estas chaves existem nesta versão; nome fora da lista é sempre desligado.
const char* const CONHECIDAS[] = {"rede_modulo_marca", "diagnosticar", "suporte_proposta", "perfis_fabricante",
                                  "camera_ia", "camera_ia_beta", "camera_ia_pausa", "camera_ia_fotos",
                                  "detetive",          // 2.5.118: gatilhos automáticos e avisos do Detetive das conexões
                                  "detetive_operador", // 2.5.118: o Detetive registra a câmera que o agente não anunciou
                                  "motor_unico",       // 2.5.120: motor do Orca em segundo plano, tela única (botões honestos, E1)
                                  "filuna_u1_regra"};  // 2.5.120: trava da U1, regra nova A-D (padrão ligada, ver u1_regra_nova)

constexpr const char* CFG_SERVIDOR = "filuna_chaves_servidor"; // {"conta": <hash do token>, "chaves": {...}}
constexpr const char* CFG_LOCAL    = "filuna_chaves_local";    // {"nome": true} — teste interno

std::atomic<bool> g_perguntando{false};
std::atomic<bool> g_motor_unico{false};     // motor_unico(): valor guardado
std::atomic<bool> g_motor_unico_lido{false}; // já foi lido ao menos uma vez?
std::atomic<bool> g_u1_regra_nova{true};     // u1_regra_nova(): valor guardado (padrão: regra nova)
std::atomic<bool> g_u1_regra_lida{false};
std::time_t       g_ultima{0};

bool conhecida(const std::string& nome)
{
    for (const char* c : CONHECIDAS)
        if (nome == c)
            return true;
    return false;
}

std::string conta_atual()
{
    AppConfig* cfg = wxGetApp().app_config;
    const std::string token = cfg != nullptr ? cfg->get("filuna_token") : std::string();
    return token.empty() ? std::string() : std::to_string(std::hash<std::string>{}(token));
}

json cfg_json(const char* chave)
{
    AppConfig* cfg = wxGetApp().app_config;
    if (cfg == nullptr)
        return json::object();
    const json v = json::parse(cfg->get(chave), nullptr, false);
    return v.is_object() ? v : json::object();
}

bool verdadeiro(const json& obj, const std::string& nome)
{
    return obj.contains(nome) && obj[nome].is_boolean() && obj[nome].get<bool>();
}

// filuna_u1_regra: o valor só conta quando vem escrito (booleano, 0/1 ou "antiga"/"nova"); ausente = não disse nada.
std::optional<bool> explicita(const json& obj, const std::string& nome)
{
    if (!obj.is_object() || !obj.contains(nome))
        return std::nullopt;
    const json& v = obj[nome];
    if (v.is_boolean())
        return v.get<bool>();
    if (v.is_number())
        return v.get<double>() != 0;
    if (v.is_string()) {
        const std::string t = v.get<std::string>();
        if (t == "1" || t == "nova")
            return true;
        if (t == "0" || t == "antiga")
            return false;
    }
    return std::nullopt;
}

// Regra da trava da U1: local (teste interno) vence; depois a resposta guardada do servidor desta conta, se trouxe a
// chave; senão, regra NOVA (a antiga bloqueia G-code oficial da Snapmaker; FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md 14.3).
bool ler_u1_regra_nova()
{
    if (const auto v = explicita(cfg_json(CFG_LOCAL), "filuna_u1_regra"))
        return *v;
    const json srv = cfg_json(CFG_SERVIDOR);
    const std::string conta = conta_atual();
    if (!conta.empty() && srv.value("conta", std::string()) == conta && srv.contains("chaves"))
        if (const auto v = explicita(srv["chaves"], "filuna_u1_regra"))
            return *v;
    return true;
}

} // namespace

bool ligada(const std::string& nome)
{
    if (!conhecida(nome))
        return false;
    if (verdadeiro(cfg_json(CFG_LOCAL), nome))
        return true;
    const json srv = cfg_json(CFG_SERVIDOR);
    // a resposta guardada vale só para a mesma conta (outra conta neste computador não herda as chaves)
    const std::string conta = conta_atual();
    if (conta.empty() || srv.value("conta", std::string()) != conta || !srv.contains("chaves") || !srv["chaves"].is_object())
        return false;
    return verdadeiro(srv["chaves"], nome);
}

bool motor_unico()
{
    if (!g_motor_unico_lido.exchange(true))
        g_motor_unico = ligada("motor_unico");
    return g_motor_unico;
}

bool u1_regra_nova()
{
    if (!g_u1_regra_lida.exchange(true))
        g_u1_regra_nova = ler_u1_regra_nova();
    return g_u1_regra_nova;
}

json todas()
{
    json r = json::object();
    for (const char* c : CONHECIDAS)
        r[c] = std::string(c) == "filuna_u1_regra" ? u1_regra_nova() : ligada(c);
    return r;
}

void atualizar()
{
    AppConfig* cfg = wxGetApp().app_config;
    const std::string token = cfg != nullptr ? cfg->get("filuna_token") : std::string();
    // motor_unico: a conta pode ter mudado (ou saído); relê o que já está guardado para ela
    g_motor_unico      = ligada("motor_unico");
    g_motor_unico_lido = true;
    g_u1_regra_nova    = ler_u1_regra_nova();
    g_u1_regra_lida    = true;
    if (token.empty() || g_perguntando.exchange(true))
        return;
    g_ultima = std::time(nullptr);
    const std::string base  = filuna_site_base();
    const std::string conta = std::to_string(std::hash<std::string>{}(token));
    std::thread([base, token, conta] {
        json chaves;
        bool resposta = false;
        Http http = Http::get(base + "/api/slicer/v1/chaves");
        http.tls_verify(true);
        http.timeout_connect(8);
        http.timeout_max(20);
        http.header("Authorization", "Bearer " + token)
            .on_complete([&](std::string corpo, unsigned status) {
                const json doc = json::parse(corpo, nullptr, false);
                if (status == 200 && doc.is_object() && doc.contains("chaves") && doc["chaves"].is_object()) {
                    chaves   = json::object();
                    for (const char* c : CONHECIDAS) {
                        // filuna_u1_regra só é guardada quando o servidor a manda (ausente não volta à regra antiga)
                        if (std::string(c) == "filuna_u1_regra") {
                            if (const auto v = explicita(doc["chaves"], c))
                                chaves[c] = *v;
                            continue;
                        }
                        chaves[c] = verdadeiro(doc["chaves"], c);
                    }
                    resposta = true;
                }
            })
            .on_error([](std::string, std::string erro, unsigned status) {
                // 404 = servidor ainda sem as chaves: tudo continua desligado, como na 2.5.106
                BOOST_LOG_TRIVIAL(info) << "Filuna chaves: sem resposta do servidor (" << status << ") " << erro;
            })
            .perform_sync();
        wxGetApp().CallAfter([chaves, resposta, conta] {
            g_perguntando = false;
            if (!resposta)
                return;
            if (AppConfig* c = wxGetApp().app_config)
                c->set(CFG_SERVIDOR, json({{"conta", conta}, {"chaves", chaves}}).dump());
            g_motor_unico      = ligada("motor_unico"); // resposta nova do servidor
            g_motor_unico_lido = true;
            g_u1_regra_nova    = ler_u1_regra_nova();
            g_u1_regra_lida    = true;
            FilunaPanel::broadcast("chaves", todas());
            FilunaPerfisFabricante::atualizar(); // item 5: catálogo assinado do servidor (só com a chave ligada)
            FilunaCameraIA::atualizar();         // item 7: modelo assinado da IA da câmera (só com a chave ligada)
        });
    }).detach();
}

std::optional<json> acao(const std::string& nome, const json& dados)
{
    (void) dados;
    if (nome == "chaves.ler") {
        // de 10 em 10 minutos, no máximo, pergunta de novo em segundo plano; a tela usa o que já está guardado
        if (std::time(nullptr) - g_ultima > 600)
            atualizar();
        return json({{"chaves", todas()}});
    }
    return std::nullopt;
}

}}} // namespace Slic3r::GUI::FilunaChaves
