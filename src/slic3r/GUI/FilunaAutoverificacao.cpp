#include "FilunaAutoverificacao.hpp"

#include "FilunaDiagnostico.hpp"
#include "FilunaDispositivos.hpp"
#include "FilunaPanel.hpp"
#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "libslic3r/AppConfig.hpp"
#include "libslic3r/Utils.hpp"
#include "libslic3r_version.h"
#include "GUI.hpp"
#include "libslic3r/PrintConfig.hpp"
#include "slic3r/Utils/CrealityPrint.hpp"
#include "slic3r/Utils/FilunaCameraUrls.hpp"
#include "slic3r/Utils/PrintHost.hpp"
#include "slic3r/Utils/Http.hpp"
#include "slic3r/Utils/FilunaParaOSite.hpp"

#include <algorithm>
#include <atomic>
#include <ctime>
#include <chrono>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <boost/filesystem.hpp>
#include <boost/filesystem/fstream.hpp>
#include <boost/log/trivial.hpp>

#include <wx/dialog.h>
#include <wx/sizer.h>
#include <wx/utils.h>

namespace Slic3r { namespace GUI { namespace FilunaAutoverificacao {

using json = nlohmann::json;

namespace {

// Os passos, na ordem da tela. Os textos que a Filuna fala ficam na tela (pt, es, en).
const char* const PASSOS[] = {"conexao", "sensores", "multicor", "camera", "arquivo", "bico", "mesa", "salvar"};
const char* const ARQUIVO_TESTE = "filuna-autoverificacao.gcode";

std::mutex& mtx()
{
    static std::mutex m;
    return m;
}
json& estado_atual()
{
    static json e = json::object();
    return e;
}
std::atomic<bool> g_rodando{false};
std::atomic<bool> g_parar{false};

template<class F> auto na_tela(F f) -> decltype(f())
{
    using R   = decltype(f());
    auto prom = std::make_shared<std::promise<R>>();
    auto fut  = prom->get_future();
    wxGetApp().CallAfter([prom, f]() mutable {
        try {
            prom->set_value(f());
        } catch (...) {
            prom->set_exception(std::current_exception());
        }
    });
    if (fut.wait_for(std::chrono::seconds(10)) != std::future_status::ready)
        throw std::runtime_error("o programa não respondeu a tempo");
    return fut.get();
}

json cartao(const std::string& dev_id)
{
    return na_tela([dev_id]() -> json {
        const json e = FilunaDispositivos::estado();
        for (const auto& c : e.value("impressoras", json::array()))
            if (c.value("dev_id", std::string()) == dev_id)
                return c;
        return json::object();
    });
}

void publicar()
{
    json e;
    {
        std::lock_guard<std::mutex> l(mtx());
        e = estado_atual();
    }
    wxGetApp().CallAfter([e] { FilunaPanel::broadcast("autoverificacao.estado", e); });
}

// Muda um passo: estado "fazendo", "ok", "atencao", "falha", "pulado" ou "interrompido", e o detalhe técnico.
void passo(const std::string& id, const std::string& estado, const std::string& detalhe = std::string(), const json& extra = json())
{
    {
        std::lock_guard<std::mutex> l(mtx());
        for (auto& p : estado_atual()["passos"])
            if (p.value("id", std::string()) == id) {
                p["estado"]  = estado;
                p["detalhe"] = detalhe;
                if (!extra.is_null())
                    p["dados"] = extra;
            }
        estado_atual()["atual"] = id;
    }
    publicar();
}

std::string so_ip(const std::string& host) { return host.substr(0, host.find(':')); }

bool moonraker(const std::string& ag) { return ag == "snapmaker" || ag == "qidi" || ag == "crealityprint" || ag == "moonraker"; }

// Uma imagem de verdade (JPEG) num endereço de foto da câmera, em até 6 s. A imagem não sai do computador.
bool foto_responde(const std::string& url)
{
    bool ok = false;
    Http::get(url)
        .timeout_connect(3)
        .timeout_max(6)
        .on_complete([&](std::string body, unsigned status) {
            ok = status == 200 && body.size() > 500 && (unsigned char) body[0] == 0xFF && (unsigned char) body[1] == 0xD8;
        })
        .on_error([&](std::string, std::string, unsigned) { ok = false; })
        .perform_sync();
    return ok;
}

// Endereços de foto para tentar, do mais provável ao menos: o que o agente da marca informou (trocando vídeo por
// foto), depois as portas comuns do Klipper/Creality (80, 8080, 4408) e o caminho do Moonraker.
std::vector<std::string> enderecos_camera(const std::string& dev_id, const std::string& ip)
{
    std::vector<std::string> v;
    auto por = [&v](std::string u) {
        if (!u.empty() && std::find(v.begin(), v.end(), u) == v.end())
            v.push_back(std::move(u));
    };
    std::string do_agente = Filuna::camera_url(dev_id);
    if (!do_agente.empty()) {
        const auto p = do_agente.find("action=stream");
        if (p != std::string::npos)
            por(std::string(do_agente).replace(p, 13, "action=snapshot"));
        por(do_agente);
    }
    if (!ip.empty()) {
        por("http://" + ip + "/webcam/?action=snapshot");
        por("http://" + ip + ":8080/?action=snapshot");
        por("http://" + ip + ":4408/webcam/?action=snapshot");
        por("http://" + ip + "/webcam/snapshot");
        por("http://" + ip + ":8080/snapshot");
    }
    return v;
}

json testar_camera(const std::string& dev_id, const json& c)
{
    const std::string ag = c.value("agente", std::string());
    const std::string ip = so_ip(c.value("ip", std::string()));
    // Bambu Lab: o vídeo vem pela própria impressora (protocolo dela), não por endereço de foto
    if (ag == "filuna_bambu_lan" || ag == "bbl")
        return c.value("camera", false) ? json{{"estado", "ok"}, {"detalhe", "câmera da Bambu Lab pelo vídeo da própria impressora"}}
                                        : json{{"estado", "pulado"}, {"detalhe", "a impressora não informa câmera"}};
    // Creality com câmera WebRTC (K2, K1C novo, Hi): o vídeo abre pela tela (ponte do navegador embutido); não existe
    // endereço de foto para testar, e o marcador "webrtc://" do agente não é um endereço que se abre
    if (c.value("camera_webrtc", false) || c.value("camera_url", std::string()) == "creality-webrtc/flv" ||
        Filuna::camera_url(dev_id).rfind("webrtc://", 0) == 0)
        return {{"estado", "ok"}, {"detalhe", "câmera WebRTC detectada (abre pela tela)"}};
    std::vector<std::string> tentou;
    for (const auto& u : enderecos_camera(dev_id, ip)) {
        if (g_parar.load())
            return {{"estado", "interrompido"}};
        tentou.push_back(u);
        if (foto_responde(u))
            return {{"estado", "ok"}, {"detalhe", u}, {"camera_url", u}, {"tentativas", (int) tentou.size()}};
    }
    if (tentou.empty())
        return {{"estado", "pulado"}, {"detalhe", "sem endereço de rede para procurar a câmera"}};
    if (ag == "crealityprint")   // na linha Ender-3 V3 a câmera é um acessório vendido à parte (porta 8080)
        return {{"estado", "pulado"},
                {"detalhe", "nenhuma câmera respondeu: na Creality a câmera é um acessório à parte (" + std::to_string(tentou.size()) +
                                " endereços tentados)"}};
    return {{"estado", c.value("camera", false) ? "falha" : "pulado"},
            {"detalhe", (c.value("camera", false) ? "a impressora diz que tem câmera, mas nenhuma porta respondeu: "
                                                  : "nenhuma câmera respondeu (talvez a impressora não tenha): ") +
                            std::to_string(tentou.size()) + " endereços tentados"}};
}

// Envio de arquivo sem imprimir: manda um G-code só com um comentário e apaga em seguida (Klipper/Moonraker).
json testar_arquivo(const json& c)
{
    const std::string ag = c.value("agente", std::string());
    if (!moonraker(ag))
        return {{"estado", "pulado"}, {"detalhe", "nesta marca o arquivo vai junto com o pedido de impressão; o teste fica para a primeira impressão"}};
    const std::string ip = c.value("ip", std::string());
    namespace fs = boost::filesystem;
    const fs::path arq = fs::temp_directory_path() / ARQUIVO_TESTE;
    {
        fs::ofstream f(arq);
        f << "; Filuna: arquivo de teste da autoverificacao. Nao imprime nada e e apagado em seguida.\n";
    }
    // Moonraker: na porta 7125 e na porta da página da impressora (80), do mesmo jeito que a conexão procura
    std::vector<std::string> hosts;
    if (ip.find(':') != std::string::npos)
        hosts.push_back(ip);
    else
        hosts = {ip + ":7125", ip};
    bool        enviou = false, apagou = false;
    std::string erro, host;
    for (const auto& h : hosts) {
        Http::post("http://" + h + "/server/files/upload")
            .form_add_file("file", arq, ARQUIVO_TESTE)
            .timeout_connect(4)
            .timeout_max(20)
            .on_complete([&](std::string, unsigned st) { enviou = st == 200 || st == 201; })
            .on_error([&](std::string, std::string e, unsigned st) {
                if (!erro.empty())
                    erro += " | ";
                erro += e + " (" + std::to_string(st) + ")";
            })
            .perform_sync();
        if (enviou) {
            host = h;
            break;
        }
    }
    if (enviou)
        Http::del("http://" + host + "/server/files/gcodes/" + ARQUIVO_TESTE)
            .timeout_connect(4)
            .timeout_max(15)
            .on_complete([&](std::string, unsigned st) { apagou = st == 200; })
            .on_error([&](std::string, std::string, unsigned) { apagou = false; })
            .perform_sync();
    std::string caminho = "Moonraker";
    if (!enviou && ag == "crealityprint" && !ip.empty()) {
        // Placa de fábrica da Creality (KE e irmãs) sem Moonraker: o caminho da marca, o mesmo da impressão,
        // só que sem mandar começar
        DynamicPrintConfig cfg;
        cfg.set_key_value("print_host", new ConfigOptionString(so_ip(ip)));
        cfg.set_key_value("print_host_webui", new ConfigOptionString(std::string()));
        cfg.set_key_value("printhost_cafile", new ConfigOptionString(std::string()));
        cfg.set_key_value("printhost_port", new ConfigOptionString(std::string()));
        cfg.set_key_value("printhost_apikey", new ConfigOptionString(std::string()));
        cfg.set_key_value("printhost_ssl_ignore_revoke", new ConfigOptionBool(false));
        CrealityPrint   creality(&cfg);
        PrintHostUpload up;
        up.source_path = arq;
        up.upload_path = ARQUIVO_TESTE;
        up.post_action = PrintHostPostUploadAction::None;
        std::string erro_creality;
        enviou = creality.upload(
            up, [](Http::Progress, bool&) {}, [&erro_creality](wxString e) { erro_creality = into_u8(e); }, [](wxString, wxString) {});
        if (enviou) {
            // o pedido de apagar vai pela 9999, mas a impressora não confirma: não dizemos "apagado" sem ver
            caminho = "creality";
            creality.delete_file(ARQUIVO_TESTE);
            apagou = true;
        } else
            erro += " | caminho da Creality: " + erro_creality;
    }
    boost::system::error_code ec;
    fs::remove(arq, ec);
    if (!enviou)
        return {{"estado", "falha"}, {"detalhe", "a impressora não recebeu o arquivo de teste: " + erro}};
    return {{"estado", apagou ? "ok" : "atencao"},
            {"detalhe", caminho == "creality" ? std::string("arquivo de teste enviado pelo caminho da Creality; pedimos para a impressora apagá-lo")
                        : apagou ? "arquivo de teste enviado e apagado (" + caminho + ")"
                               : "arquivo enviado (" + caminho + "), mas não deu para apagar (" + std::string(ARQUIVO_TESTE) + ")"},
            {"caminho", caminho}};
}

std::string token()
{
    AppConfig* cfg = wxGetApp().app_config;
    return cfg != nullptr ? cfg->get("filuna_token") : std::string();
}

// Relatório para o site: homologação por modelo e chamado para a equipe quando algo falhou.
json enviar_relatorio(const json& relatorio)
{
    const std::string tk = token();
    if (tk.empty())
        return {{"aviso", "sem conta"}};
    json resposta = json::object();
    Http::post(filuna_site_base() + "/api/slicer/v1/autoverificacao")
        .header("Authorization", "Bearer " + tk)
        .header("Content-Type", "application/json")
        // 2.5.120 (E1b, plano seção 13.7): nada de IP, código, série ou token de vídeo vai ao site
        .set_post_body(::Slic3r::Filuna::para_o_site(relatorio).dump(-1, ' ', false, json::error_handler_t::replace))
        .timeout_connect(5)
        .timeout_max(30)
        .on_complete([&](std::string body, unsigned) {
            const json j = json::parse(body, nullptr, false);
            if (j.is_object())
                resposta = j;
        })
        .on_error([&](std::string body, std::string erro, unsigned st) {
            resposta = {{"aviso", "o site não recebeu: " + erro + " (" + std::to_string(st) + ")"}};
        })
        .perform_sync();
    return resposta;
}

void executar(std::string dev_id)
{
    json c;
    auto parou = [&]() {
        if (!g_parar.load())
            return false;
        std::lock_guard<std::mutex> l(mtx());
        for (auto& p : estado_atual()["passos"])
            if (p.value("estado", std::string()) == "espera" || p.value("estado", std::string()) == "fazendo")
                p["estado"] = "interrompido";
        return true;
    };
    json autoconfig = json::object();

    // 1. conexão (espera até 20 s a impressora responder)
    passo("conexao", "fazendo");
    for (int i = 0; i < 10 && !g_parar.load(); ++i) {
        try {
            c = cartao(dev_id);
        } catch (...) {
        }
        if (c.value("ligada", false))
            break;
        std::this_thread::sleep_for(std::chrono::seconds(2));
    }
    if (parou())
        goto fim;
    if (!c.value("ligada", false)) {
        passo("conexao", "falha", "a impressora não respondeu em 20 s");
        for (const char* id : {"sensores", "multicor", "camera", "arquivo", "bico", "mesa"})
            passo(id, "pulado", "sem conexão");
        goto salvar;
    }
    passo("conexao", "ok", c.value("conexao", std::string()) + " " + c.value("agente", std::string()));
    {
        std::lock_guard<std::mutex> l(mtx());
        estado_atual()["nome"]   = c.value("nome", std::string());
        estado_atual()["modelo"] = c.value("modelo_nome", c.value("modelo", std::string()));
    }

    // 2. sensores: temperaturas e o que mais a impressora informa
    passo("sensores", "fazendo");
    {
        json lidos = json::array();
        const json bico = c.value("bico", json::object()), mesa = c.value("mesa", json::object());
        if (bico.contains("atual") && bico["atual"].is_number())
            lidos.push_back("temperatura do bico");
        if (mesa.contains("atual") && mesa["atual"].is_number())
            lidos.push_back("temperatura da mesa");
        const json ex = c.value("extra", json::object());
        for (const char* k : {"ventiladores", "sensor_filamento", "firmware", "potencia", "camara"})
            if (ex.contains(k))
                lidos.push_back(k);
        passo("sensores", lidos.size() >= 2 ? "ok" : (lidos.empty() ? "falha" : "atencao"),
              std::to_string(lidos.size()) + " leituras", lidos);
        if (ex.contains("firmware"))
            autoconfig["firmware"] = ex["firmware"];
    }
    if (parou())
        goto fim;

    // 3. multicor
    passo("multicor", "fazendo");
    {
        const json cores = c.value("cores", json::array());
        const int  n     = cores.is_array() ? (int) cores.size() : 0;
        autoconfig["multicor"] = n > 1;
        passo("multicor", "ok", n > 1 ? "multicolor: " + std::to_string(n) + " posições" : "cor única", json{{"posicoes", n}});
    }
    if (parou())
        goto fim;

    // 4. câmera
    passo("camera", "fazendo");
    {
        const json r = testar_camera(dev_id, c);
        if (r.contains("camera_url"))
            autoconfig["camera_url"] = r["camera_url"];
        passo("camera", r.value("estado", std::string("falha")), r.value("detalhe", std::string()));
    }
    if (parou())
        goto fim;

    // 5. envio de arquivo (sem imprimir)
    passo("arquivo", "fazendo");
    {
        const json r = testar_arquivo(c);
        autoconfig["envio_arquivo"] = r.value("estado", std::string());
        passo("arquivo", r.value("estado", std::string("falha")), r.value("detalhe", std::string()));
    }
    if (parou())
        goto fim;

    // 6 e 7. bico 120 °C e mesa 50 °C (e desliga)
    for (const bool mesa : {false, true}) {
        const char* id = mesa ? "mesa" : "bico";
        passo(id, "fazendo");
        json r;
        try {
            r = FilunaDiagnostico::aquecer_e_voltar(dev_id, mesa, mesa ? 50 : 120);
        } catch (const std::exception& e) {
            r = {{"resultado", "falha"}, {"texto", e.what()}};
        }
        const std::string res = r.value("resultado", std::string("falha"));
        passo(id, res == "ok" ? "ok" : res == "atencao" ? "atencao" : res == "pulado" ? "pulado" : res == "interrompido" ? "interrompido" : "falha",
              r.value("texto", std::string()),
              json{{"tempo_ate_alvo_s", r.value("tempo_ate_alvo_s", json())}, {"alvo", r.value("alvo", json())}});
        if (parou())
            goto fim;
    }

salvar:
    // 8. grava o que funcionou na conexão da conta
    passo("salvar", "fazendo");
    {
        autoconfig["verificada_em"] = (long long) std::time(nullptr);
        json r;
        try {
            r = na_tela([dev_id, autoconfig] { return FilunaDispositivos::salvar_autoconfig(dev_id, autoconfig); });
        } catch (const std::exception& e) {
            r = {{"erro", e.what()}};
        }
        passo("salvar", r.contains("erro") ? "atencao" : "ok", r.value("erro", std::string("configuração guardada na sua conta")));
    }

fim:
    {
        json rel;
        {
            std::lock_guard<std::mutex> l(mtx());
            estado_atual()["fim"] = true;
            estado_atual()["interrompida"] = g_parar.load();
            rel = estado_atual();
        }
        rel["agente"]       = c.value("agente", std::string());
        rel["modelo_id"]    = c.value("modelo", std::string());
        rel["conexao"]      = c.value("conexao", std::string());
        rel["versao"]       = std::string(SLIC3R_VERSION);
        rel["autoconfig"]   = autoconfig;
        const json resposta = enviar_relatorio(rel);
        {
            std::lock_guard<std::mutex> l(mtx());
            estado_atual()["site"] = resposta;
        }
        publicar();
        BOOST_LOG_TRIVIAL(info) << "Filuna Autoverificação: " << dev_id << " terminou" << (g_parar.load() ? " (interrompida)" : "");
    }
    g_rodando = false;
}

class Janela;
Janela* g_janela = nullptr;

class Janela : public wxDialog
{
public:
    Janela()
        : wxDialog(wxGetApp().mainframe, wxID_ANY, "Filuna", wxDefaultPosition, wxGetApp().mainframe->FromDIP(wxSize(640, 720)),
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    {
        SetBackgroundColour(wxColour(0xED, 0xEB, 0xE7));
        auto* sizer = new wxBoxSizer(wxVERTICAL);
        sizer->Add(new FilunaPanel(this, "autoverificacao.html"), 1, wxEXPAND);
        SetSizer(sizer);
        Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent& e) {
            // fechar no X durante o teste: a tela pede a confirmação de parar
            if (g_rodando.load()) {
                FilunaPanel::broadcast("autoverificacao.pedir_parada", json::object());
                e.Veto();
                return;
            }
            fechar();
        });
        CentreOnParent();
        g_janela = this;
    }
    ~Janela() override
    {
        if (g_janela == this)
            g_janela = nullptr;
    }
    void fechar()
    {
        if (m_fechando)
            return;
        m_fechando = true;
        Hide();
        CallAfter([this] { Destroy(); });
    }

private:
    bool m_fechando{false};
};

void abrir_janela()
{
    if (wxGetApp().mainframe == nullptr)
        return;
    if (g_janela != nullptr) {
        g_janela->Raise();
        return;
    }
    (new Janela())->Show();
}

json iniciar(const std::string& dev_id)
{
    if (dev_id.empty())
        return {{"erro", "Impressora não informada."}};
    bool esperado = false;
    if (!g_rodando.compare_exchange_strong(esperado, true))
        return {{"erro", "Já tem uma verificação rodando."}};
    g_parar = false;
    {
        std::lock_guard<std::mutex> l(mtx());
        json passos = json::array();
        for (const char* id : PASSOS)
            passos.push_back({{"id", id}, {"estado", "espera"}});
        estado_atual() = {{"dev_id", dev_id}, {"passos", passos}, {"fim", false}, {"inicio", (long long) std::time(nullptr)}};
    }
    publicar();
    std::thread(executar, dev_id).detach();
    return {{"ok", true}};
}

} // namespace

bool rodando() { return g_rodando.load(); }

void abrir(const std::string& dev_id, bool automatica)
{
    if (automatica && wxGetEnv("FILUNA_AUTOVERIFICACAO", nullptr)) {
        wxString v;
        wxGetEnv("FILUNA_AUTOVERIFICACAO", &v);
        if (v == "0")
            return;
    }
    if (!g_rodando.load())
        iniciar(dev_id);
    abrir_janela();
}

std::optional<json> acao(const std::string& nome, const json& d)
{
    if (nome == "autoverificacao.iniciar") {
        const std::string dev = d.value("dev_id", std::string());
        wxGetApp().CallAfter([dev] { abrir(dev, false); });
        return json{{"ok", true}};
    }
    if (nome == "autoverificacao.dados") {
        std::lock_guard<std::mutex> l(mtx());
        return estado_atual();
    }
    if (nome == "autoverificacao.parar") {
        g_parar = true;
        FilunaDiagnostico::parar(); // desliga bico, mesa e cooler na hora
        return json{{"ok", true}};
    }
    if (nome == "autoverificacao.fechar") {
        if (g_janela != nullptr)
            g_janela->CallAfter([] {
                if (g_janela != nullptr)
                    g_janela->fechar();
            });
        return json::object();
    }
    return std::nullopt;
}

}}} // namespace Slic3r::GUI::FilunaAutoverificacao
