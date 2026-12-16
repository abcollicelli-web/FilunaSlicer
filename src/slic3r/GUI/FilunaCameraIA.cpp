#include "FilunaCameraIA.hpp"

#include "FilunaChaves.hpp"
#include "FilunaIdioma.hpp"
#include "FilunaPanel.hpp"
#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "libslic3r/AppConfig.hpp"
#include "libslic3r/BoundingBox.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/Semver.hpp"
#include "libslic3r/Utils.hpp"
#include "slic3r/Filuna/FilunaRecursos.hpp"
#include "slic3r/Utils/Http.hpp"

#include <wx/timer.h>

#include <boost/beast/core/detail/base64.hpp>
#include <boost/filesystem.hpp>
#include <boost/log/trivial.hpp>
#include <boost/nowide/fstream.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <ctime>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <set>
#include <thread>
#include <vector>

namespace Slic3r { namespace GUI { namespace FilunaCameraIA {

using nlohmann::json;
namespace fs = boost::filesystem;

namespace {

// A mesma chave pública das correções de perfis e dos perfis dos fabricantes: o servidor assina com ela.
constexpr const char* CHAVE         = "54e050b44876dfb8738a9913aa323f89b4df4cc20813ba8d7aa8e223706a43b1";
constexpr const char* TIPO          = "camera_ia_modelo";
constexpr int         TIQUE_MS      = 10000; // a vigia olha cada impressora imprimindo a cada 10 s
constexpr size_t      FOTO_MAX      = 2u * 1024u * 1024u;
constexpr int         RETORNOS_MAX  = 500;   // guardados no PC; os mais velhos saem

std::mutex               g_trava;
json                     g_modelo;    // cache (nulo = ler de novo)
bool                     g_lido = false;
std::atomic<bool>        g_perguntando{false};
std::unique_ptr<wxTimer> g_tique;

std::string ler(const fs::path& p)
{
    boost::nowide::ifstream f(p.string(), std::ios::binary);
    if (!f)
        return std::string();
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

fs::path pasta() { return fs::path(data_dir()) / "filuna" / "camera-ia"; }
fs::path arquivo_servidor() { return pasta() / "modelo.assinado.json"; }
fs::path arquivo_embutido() { return fs::path(resources_dir()) / "web" / "filuna" / "ia" / "modelo.assinado.json"; }

// Cabeça válida: classes, pesos (uma linha por classe, do tamanho das características), viés, média e desvio.
bool valido(const json& m)
{
    if (!m.is_object() || m.value("tipo", std::string()) != TIPO || !Semver::parse(m.value("versao", std::string())))
        return false;
    const json& c = m.contains("classes") ? m["classes"] : json();
    const json& w = m.contains("pesos") ? m["pesos"] : json();
    const json& b = m.contains("vies") ? m["vies"] : json();
    const int   n = m.value("dimensao", 0);
    if (!c.is_array() || c.size() < 2 || !w.is_array() || w.size() != c.size() || !b.is_array() || b.size() != c.size() || n <= 0)
        return false;
    for (const json& linha : w)
        if (!linha.is_array() || int(linha.size()) != n)
            return false;
    for (const char* k : {"media", "desvio"})
        if (!m.contains(k) || !m[k].is_array() || int(m[k].size()) != n)
            return false;
    return c[0] == "ok";
}

// {documento (texto exato), assinatura} -> cabeça conferida ou nulo.
json conferir(const std::string& texto)
{
    const json pacote = json::parse(texto, nullptr, false);
    if (!pacote.is_object() || !pacote.contains("documento") || !pacote["documento"].is_string() || !pacote.contains("assinatura") ||
        !pacote["assinatura"].is_string())
        return json();
    const std::string doc = pacote["documento"].get<std::string>();
    if (!Slic3r::Filuna::Recursos::verificar_ed25519(doc, pacote["assinatura"].get<std::string>(), CHAVE)) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna IA da câmera: modelo com assinatura inválida, ignorado";
        return json();
    }
    json m = json::parse(doc, nullptr, false);
    return valido(m) ? m : json();
}

bool mais_novo(const json& a, const json& b)
{
    if (a.is_null())
        return false;
    if (b.is_null())
        return true;
    const auto va = Semver::parse(a.value("versao", std::string())), vb = Semver::parse(b.value("versao", std::string()));
    return va && (!vb || *va > *vb);
}

json carregar()
{
    json emb = conferir(ler(arquivo_embutido()));
    json srv = conferir(ler(arquivo_servidor()));
    if (!emb.is_null())
        emb["origem"] = "programa";
    if (mais_novo(srv, emb)) {
        srv["origem"] = "servidor";
        return srv;
    }
    return emb;
}

std::string agora_iso()
{
    const std::time_t t = std::time(nullptr);
    std::tm           u{};
#ifdef _WIN32
    gmtime_s(&u, &t);
#else
    gmtime_r(&t, &u);
#endif
    char b[32];
    std::strftime(b, sizeof(b), "%Y-%m-%dT%H:%M:%SZ", &u);
    return b;
}

// "data:image/jpeg;base64,..." -> bytes do JPEG (vazio se não for JPEG ou passar do tamanho).
std::string jpeg_da_foto(const std::string& data_url)
{
    const std::string pre = "data:image/jpeg;base64,";
    if (data_url.compare(0, pre.size(), pre) != 0)
        return std::string();
    const std::string b64 = data_url.substr(pre.size());
    if (b64.size() > FOTO_MAX * 4 / 3 + 8)
        return std::string();
    std::string bytes(boost::beast::detail::base64::decoded_size(b64.size()), '\0');
    const auto  r = boost::beast::detail::base64::decode(bytes.data(), b64.data(), b64.size());
    bytes.resize(r.first);
    return bytes.size() > 3 && (unsigned char) bytes[0] == 0xFF && (unsigned char) bytes[1] == 0xD8 ? bytes : std::string();
}

void postar(const std::string& caminho, const json& corpo)
{
    AppConfig*        cfg   = wxGetApp().app_config;
    const std::string token = cfg != nullptr ? cfg->get("filuna_token") : std::string();
    if (token.empty())
        return; // sem conta não há para quem avisar
    const std::string url = filuna_site_base() + caminho;
    std::thread([url, token, corpo] {
        Http::post(url)
            .header("Content-Type", "application/json")
            .header("Authorization", "Bearer " + token)
            .set_post_body(corpo.dump())
            .timeout_connect(8)
            .timeout_max(30)
            .on_complete([url](std::string, unsigned st) { BOOST_LOG_TRIVIAL(info) << "Filuna IA da câmera: " << url << " -> " << st; })
            .on_error([url](std::string, std::string erro, unsigned st) {
                BOOST_LOG_TRIVIAL(info) << "Filuna IA da câmera: " << url << " falhou (" << st << ") " << erro;
            })
            .perform_sync();
    }).detach();
}

json retornos_contar()
{
    int falha = 0, nao = 0;
    boost::system::error_code ec;
    const fs::path            p = pasta() / "retornos";
    if (fs::is_directory(p, ec))
        for (fs::directory_iterator it(p, ec), fim; !ec && it != fim; it.increment(ec)) {
            if (it->path().extension() != ".json")
                continue;
            const json r = json::parse(ler(it->path()), nullptr, false);
            if (r.is_object())
                (r.value("resposta", std::string()) == "falha" ? falha : nao)++;
        }
    return json{{"era_falha", falha}, {"nao_era_falha", nao}};
}

// Guarda a resposta do cliente neste PC; os mais velhos saem depois de RETORNOS_MAX.
json guardar_retorno(const json& d)
{
    boost::system::error_code ec;
    const fs::path            p = pasta() / "retornos";
    fs::create_directories(p, ec);
    const auto        ms   = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    const std::string nome = std::to_string(ms);
    const std::string jpg  = jpeg_da_foto(d.value("foto", std::string()));
    json              r{{"tipo", d.value("tipo", std::string())},
                        {"resposta", d.value("resposta", std::string()) == "falha" ? "falha" : "nao_falha"},
                        {"confianca", d.value("confianca", 0.0)},
                        {"quando", agora_iso()},
                        {"modelo", d.value("modelo", std::string())},
                        {"foto", jpg.empty() ? "" : nome + ".jpg"}};
    if (!jpg.empty()) {
        boost::nowide::ofstream f((p / (nome + ".jpg")).string(), std::ios::binary | std::ios::trunc);
        f.write(jpg.data(), std::streamsize(jpg.size()));
    }
    boost::nowide::ofstream((p / (nome + ".json")).string(), std::ios::binary | std::ios::trunc) << r.dump();
    // limpa os mais velhos (nomes são a hora em ms, então a ordem do nome é a ordem do tempo)
    std::vector<fs::path> todos;
    for (fs::directory_iterator it(p, ec), fim; !ec && it != fim; it.increment(ec))
        if (it->path().extension() == ".json")
            todos.push_back(it->path());
    std::sort(todos.begin(), todos.end());
    for (size_t i = 0; i + RETORNOS_MAX < todos.size(); ++i) {
        fs::remove(todos[i], ec);
        fs::remove(fs::path(todos[i]).replace_extension(".jpg"), ec);
    }
    return r;
}

// a vigia vale com qualquer uma das duas chaves: camera_ia (equipe) ou camera_ia_beta (clientes, com aceite na tela)
bool liberada_() { return FilunaChaves::ligada("camera_ia") || FilunaChaves::ligada("camera_ia_beta"); }

void ligar_tique()
{
    if (g_tique)
        return;
    g_tique = std::make_unique<wxTimer>();
    g_tique->Bind(wxEVT_TIMER, [](wxTimerEvent&) {
        if (liberada_())
            FilunaPanel::broadcast("camera_ia.tique");
    });
    g_tique->Start(TIQUE_MS);
}

} // namespace

json modelo()
{
    std::lock_guard<std::mutex> l(g_trava);
    if (!g_lido) {
        g_modelo = carregar();
        g_lido   = true;
    }
    return g_modelo;
}

void atualizar()
{
    if (!liberada_() || g_perguntando.exchange(true))
        return;
    const std::string base  = filuna_site_base();
    AppConfig*        cfg   = wxGetApp().app_config;
    const std::string token = cfg != nullptr ? cfg->get("filuna_token") : std::string();
    const json        atual = modelo();
    std::thread([base, token, atual] {
        std::string corpo_ok;
        Http        http = Http::get(base + "/api/slicer/v1/camera-ia/modelo");
        http.tls_verify(true);
        http.timeout_connect(8);
        http.timeout_max(60);
        if (!token.empty())
            http.header("Authorization", "Bearer " + token);
        http.on_complete([&](std::string corpo, unsigned status) {
                if (status == 200)
                    corpo_ok = std::move(corpo);
            })
            .on_error([](std::string, std::string erro, unsigned status) {
                BOOST_LOG_TRIVIAL(info) << "Filuna IA da câmera: sem modelo novo no servidor (" << status << ") " << erro;
            })
            .perform_sync();
        const json m = conferir(corpo_ok);
        if (mais_novo(m, atual)) {
            const json pacote = json::parse(corpo_ok, nullptr, false);
            boost::system::error_code ec;
            fs::create_directories(pasta(), ec);
            const fs::path tmp = arquivo_servidor().string() + ".tmp";
            {
                boost::nowide::ofstream f(tmp.string(), std::ios::binary | std::ios::trunc);
                f << json({{"documento", pacote["documento"]}, {"assinatura", pacote["assinatura"]}}).dump();
            }
            fs::rename(tmp, arquivo_servidor(), ec);
            BOOST_LOG_TRIVIAL(info) << "Filuna IA da câmera: modelo " << m.value("versao", std::string()) << " do servidor";
        }
        wxGetApp().CallAfter([] {
            {
                std::lock_guard<std::mutex> l(g_trava);
                g_lido = false;
            }
            g_perguntando = false;
            FilunaPanel::broadcast("camera_ia.modelo");
        });
    }).detach();
}

namespace {
std::mutex g_conf_trava;
json       g_conf = json::object(); // os ajustes da vigia que a tela guarda neste PC (aceite, ligada, desligadas, pausa)
} // namespace

bool vigiando(const std::string& dev_id)
{
    if (!liberada_())
        return false;
    std::lock_guard<std::mutex> g(g_conf_trava);
    if (!g_conf.value("aceite", false) || !g_conf.value("geral", true))
        return false;
    const json des = g_conf.value("desligadas", json::object());
    return !(des.is_object() && des.contains(dev_id));
}

bool pausa_automatica()
{
    if (!liberada_() || !FilunaChaves::ligada("camera_ia_pausa"))
        return false;
    std::lock_guard<std::mutex> g(g_conf_trava);
    return g_conf.value("aceite", false) && g_conf.value("pausa_auto", false);
}

std::optional<json> acao(const std::string& nome, const json& d)
{
    if (nome.rfind("ia.", 0) != 0)
        return std::nullopt;
    if (nome == "ia.vigia_conf") { // a tela conta como está a vigia (vale também com a chave desligada: aí não vigia)
        std::lock_guard<std::mutex> g(g_conf_trava);
        g_conf = json{{"aceite", d.value("aceite", false)}, {"geral", d.value("geral", true)}, {"pausa_auto", d.value("pausa_auto", false)},
                      {"desligadas", d.contains("desligadas") && d["desligadas"].is_object() ? d["desligadas"] : json::object()}};
        return json{{"ok", true}};
    }
    const bool ligada = liberada_();
    if (nome == "ia.estado") {
        json r{{"ligada", ligada}};
        if (!ligada)
            return r;
        const json m                = modelo();
        r["pausa_auto_disponivel"]  = FilunaChaves::ligada("camera_ia_pausa");
        r["fotos_disponivel"]       = FilunaChaves::ligada("camera_ia_fotos");
        r["modelo"]                 = m.is_null() ? json() : json{{"versao", m.value("versao", std::string())},
                                                                  {"classes", m["classes"]},
                                                                  {"origem", m.value("origem", std::string())}};
        r["retornos"]               = retornos_contar();
        ligar_tique();
        return r;
    }
    if (!ligada)
        throw std::runtime_error(Filuna::tr("A IA da câmera não está ligada nesta conta."));
    if (nome == "ia.modelo") {
        const json m = modelo();
        // GCC acha ambígua a conversão de json para std::optional<json>; construir o optional direto deixa o tipo claro (MSVC aceitava)
        return std::optional<json>(std::in_place, m.is_null() ? json::object() : m);
    }
    if (nome == "ia.mesa") {
        // tamanho da mesa da impressora escolhida: a tela sugere a zona da mesa na imagem com essa proporção
        const DynamicPrintConfig& cfg = wxGetApp().preset_bundle->printers.get_edited_preset().config;
        BoundingBoxf              area;
        if (const auto* pts = cfg.option<ConfigOptionPoints>("printable_area"))
            for (const Vec2d& p : pts->values)
                area.merge(p);
        const Vec2d t = area.defined ? Vec2d(area.size()) : Vec2d(220., 220.);
        return json{{"largura", t.x()}, {"profundidade", t.y()}, {"altura", cfg.has("printable_height") ? cfg.opt_float("printable_height") : 250.}};
    }
    if (nome == "ia.alerta") {
        const bool pode_foto = FilunaChaves::ligada("camera_ia_fotos") && d.value("enviar_foto", false);
        json       corpo{{"tipo", d.value("tipo", std::string())},
                         {"quando", agora_iso()},
                         {"confianca", d.value("confianca", 0.0)},
                         {"impressora_modelo", d.value("impressora_modelo", std::string())},
                         {"pausou_sozinho", d.value("pausou", false)},
                         {"modelo", d.value("modelo", std::string())}};
        if (pode_foto) {
            const std::string jpg = jpeg_da_foto(d.value("foto", std::string()));
            if (!jpg.empty())
                corpo["foto"] = d.value("foto", std::string());
        }
        postar("/api/slicer/v1/camera-ia/alerta", corpo);
        if (MainFrame* f = wxGetApp().mainframe)
            f->RequestUserAttention(wxUSER_ATTENTION_ERROR);
        return json{{"foto_enviada", corpo.contains("foto")}};
    }
    if (nome == "ia.retorno") {
        json r = guardar_retorno(d);
        bool enviou = false;
        if (d.value("enviar_treino", false) && FilunaChaves::ligada("camera_ia_fotos")) {
            const std::string foto = d.value("foto", std::string());
            if (!jpeg_da_foto(foto).empty()) {
                postar("/api/slicer/v1/camera-ia/treino",
                       json{{"tipo", r["tipo"]}, {"resposta", r["resposta"]}, {"quando", r["quando"]}, {"modelo", r["modelo"]}, {"foto", foto}});
                enviou = true;
            }
        }
        // contagem do beta: só a resposta, sem foto
        postar("/api/slicer/v1/camera-ia/contagem", json{{"evento", "retorno"}, {"detalhe", r.value("resposta", std::string())},
                                                         {"tipo", r.value("tipo", std::string())}, {"modelo", r.value("modelo", std::string())}});
        return json{{"salvo", true}, {"enviado_treino", enviou}, {"retornos", retornos_contar()}};
    }
    if (nome == "ia.contar") {
        // contagem do beta (quantos ativaram, recusaram ou ficaram sem vigia): nunca leva foto nem nome da impressora
        static const std::set<std::string> EVENTOS{"ativou", "recusou", "desativou", "inativa"};
        const std::string evento = d.value("evento", std::string());
        if (EVENTOS.count(evento) == 0)
            throw std::runtime_error("evento desconhecido");
        postar("/api/slicer/v1/camera-ia/contagem",
               json{{"evento", evento}, {"detalhe", d.value("detalhe", std::string()).substr(0, 80)}, {"modelo", d.value("modelo", std::string())}});
        return json{{"ok", true}};
    }
    return std::nullopt;
}

bool liberada() { return liberada_(); }

}}} // namespace Slic3r::GUI::FilunaCameraIA
