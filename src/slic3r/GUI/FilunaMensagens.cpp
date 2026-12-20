#include "FilunaMensagens.hpp"

#include "FilunaDispositivos.hpp"
#include "FilunaIdioma.hpp"
#include "FilunaManutencao.hpp"
#include "FilunaPanel.hpp"
#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "libslic3r/AppConfig.hpp"
#include "libslic3r/Utils.hpp"
#include "slic3r/Utils/Http.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <set>
#include <thread>

#include <boost/filesystem/path.hpp>
#include <boost/log/trivial.hpp>
#include <boost/nowide/fstream.hpp>

#include <wx/frame.h>
#include <wx/graphics.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/timer.h>
#include <wx/utils.h>

namespace Slic3r { namespace GUI { namespace FilunaMensagens {

namespace {

using json = nlohmann::json;

constexpr const char* CFG_LOCAIS = "filuna_msg_locais"; // mensagens do programa (json)
constexpr const char* CFG_LIDAS  = "filuna_msg_lidas";   // chaves já lidas (json)
constexpr const char* CFG_VISTAS = "filuna_msg_vistas";  // chaves que já abriram o cartão sozinhas (json)
constexpr size_t      MAX_CHAVES = 300;

json g_site  = json::array(); // o que o site mandou na última consulta
json g_lista = json::array(); // site + locais, a mais nova primeiro
bool g_consultando = false;

json cfg_json(const char* chave, json padrao)
{
    AppConfig* cfg = wxGetApp().app_config;
    if (cfg == nullptr)
        return padrao;
    json j = json::parse(cfg->get(chave), nullptr, false);
    return j.is_discarded() || j.type() != padrao.type() ? padrao : j;
}

void cfg_gravar(const char* chave, const json& valor)
{
    AppConfig* cfg = wxGetApp().app_config;
    if (cfg == nullptr)
        return;
    cfg->set(chave, valor.dump());
    cfg->save();
}

std::set<std::string> conjunto(const char* chave)
{
    std::set<std::string> s;
    for (const auto& k : cfg_json(chave, json::array()))
        if (k.is_string())
            s.insert(k.get<std::string>());
    return s;
}

void gravar_conjunto(const char* chave, const std::set<std::string>& s)
{
    json a = json::array();
    for (const auto& k : s)
        a.push_back(k);
    while (a.size() > MAX_CHAVES)
        a.erase(a.begin());
    cfg_gravar(chave, a);
}

std::string agora_iso()
{
    std::time_t t = std::time(nullptr);
    char        b[32];
    std::strftime(b, sizeof(b), "%Y-%m-%dT%H:%M:%SZ", std::gmtime(&t));
    return b;
}

const char* icone(const std::string& tipo)
{
    if (tipo == "oferta") return "🔥";
    if (tipo == "filamento") return "🧵";
    if (tipo == "ferramenta") return "🧰";
    if (tipo == "parametrico") return "✨";
    if (tipo == "correcao") return "🔧";
    if (tipo == "atualizacao") return "🎁";
    if (tipo == "lembrete") return "🧾";
    return "💌";
}

// Lembrete de Meu espaço › Financeiro: bobina cadastrada na troca de filamento sem nota fiscal e data, há mais de um dia.
json lembretes_financeiro()
{
    json saida = json::array();
    try {
        const boost::filesystem::path arq = boost::filesystem::path(data_dir()) / "filuna" / "local" / "financeiro.compras.json";
        boost::nowide::ifstream       in(arq.string());
        if (!in)
            return saida;
        const json fin = json::parse(in, nullptr, false);
        if (!fin.is_object())
            return saida;
        std::time_t t = std::time(nullptr) - 24 * 3600;
        char        ontem[32];
        std::strftime(ontem, sizeof(ontem), "%Y-%m-%dT%H:%M:%S", std::gmtime(&t));
        for (auto it = fin.begin(); it != fin.end(); ++it) {
            const json& f = it.value();
            if (!f.is_object() || !f.value("pendente", false) || f.value("criado", std::string()) > ontem)
                continue;
            const std::string resumo = f.value("resumo", std::string("sua bobina"));
            saida.push_back({{"chave", "f:" + it.key()}, {"tipo", "lembrete"}, {"titulo", "Lembrete da sua compra"},
                             {"texto", "Falta completar a nota fiscal e a data da compra do " + resumo +
                                           ". Leva um minutinho em Meu espaço › Financeiro."},
                             {"botao", "Completar"}, {"link", "filuna:financeiro"}, {"em", f.value("criado", std::string())}});
        }
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna mensagens: lembretes do financeiro: " << e.what();
    }
    return saida;
}

class Flutuante;
Flutuante* g_janela = nullptr;
std::string g_modo;     // sino, cartao, caixa
std::string g_destaque; // chave da mensagem do cartão

// A janela sem borda no canto inferior esquerdo da principal, com a tela mensagens.html. A forma (círculo do sino,
// cartão arredondado) recorta os cantos.
class Flutuante : public wxFrame
{
public:
    Flutuante()
        : wxFrame(wxGetApp().mainframe, wxID_ANY, wxString::FromUTF8("Filuna"), wxDefaultPosition, wxSize(10, 10),
                  wxFRAME_FLOAT_ON_PARENT | wxFRAME_NO_TASKBAR | wxBORDER_NONE | wxFRAME_SHAPED)
    {
        SetBackgroundColour(wxColour(0xFB, 0xF8, 0xF3));
        auto* sizer = new wxBoxSizer(wxVERTICAL);
        sizer->Add(new FilunaPanel(this, "mensagens.html"), 1, wxEXPAND);
        SetSizer(sizer);
        MainFrame* mf = wxGetApp().mainframe;
        mf->Bind(wxEVT_MOVE, &Flutuante::ao_mexer, this);
        mf->Bind(wxEVT_SIZE, &Flutuante::ao_mexer, this);
        mf->Bind(wxEVT_ICONIZE, &Flutuante::ao_minimizar, this);
        g_janela = this;
    }
    ~Flutuante() override
    {
        if (MainFrame* mf = wxGetApp().mainframe) {
            mf->Unbind(wxEVT_MOVE, &Flutuante::ao_mexer, this);
            mf->Unbind(wxEVT_SIZE, &Flutuante::ao_mexer, this);
            mf->Unbind(wxEVT_ICONIZE, &Flutuante::ao_minimizar, this);
        }
        if (g_janela == this)
            g_janela = nullptr;
    }

    // Tamanho em DIP do modo; altura 0 = a padrão do modo.
    void moldar(const std::string& modo, int altura)
    {
        wxSize t = modo == "sino" ? wxSize(76, 76) : modo == "caixa" ? wxSize(400, 560) : wxSize(380, altura > 0 ? altura : 260);
        if (modo == "cartao" && altura > 0)
            t.y = std::clamp(altura, 160, 520);
        m_tam = FromDIP(t);
        SetSize(m_tam);
        wxGraphicsPath forma = wxGraphicsRenderer::GetDefaultRenderer()->CreatePath();
        if (modo == "sino")
            forma.AddCircle(m_tam.x / 2.0, m_tam.y / 2.0, std::min(m_tam.x, m_tam.y) / 2.0);
        else
            forma.AddRoundedRectangle(0, 0, m_tam.x, m_tam.y, FromDIP(20));
        SetShape(forma);
        posicionar();
    }

    void posicionar()
    {
        MainFrame* mf = wxGetApp().mainframe;
        if (mf == nullptr)
            return;
        const wxRect area = mf->GetClientRect();
        // o cartão e a caixa abrem sob a barra, do lado do sino
        const wxPoint canto = mf->ClientToScreen(wxPoint(area.GetRight(), area.GetTop()));
        const int     m     = FromDIP(16);
        SetPosition(wxPoint(canto.x - m - m_tam.x, canto.y + FromDIP(64)));
    }

private:
    void ao_mexer(wxEvent& e)
    {
        e.Skip();
        if (IsShown())
            CallAfter([this] { posicionar(); });
    }
    void ao_minimizar(wxIconizeEvent& e)
    {
        e.Skip();
        if (e.IsIconized())
            Hide();
        else if (!g_modo.empty())
            ShowWithoutActivating();
    }

    wxSize m_tam{10, 10};
};

std::set<std::string> nao_lidas()
{
    const auto            lidas = conjunto(CFG_LIDAS);
    std::set<std::string> s;
    for (const auto& m : g_lista)
        if (!m.value("lida", false) && !lidas.count(m.value("chave", std::string())))
            s.insert(m.value("chave", std::string()));
    return s;
}

void esconder();

void mostrar(const std::string& modo, const std::string& destaque = std::string())
{
    if (wxGetApp().mainframe == nullptr)
        return;
    // o sino flutuante saiu: agora há um sino só, na barra de cima
    if (modo == "sino")
        return esconder();
    g_modo     = modo;
    g_destaque = destaque;
    if (g_janela == nullptr)
        new Flutuante();
    g_janela->moldar(modo, 0);
    if (!wxGetApp().mainframe->IsIconized())
        g_janela->ShowWithoutActivating();
    FilunaPanel::broadcast("mensagens", json::object());
}

void esconder()
{
    g_modo.clear();
    if (g_janela != nullptr)
        g_janela->Hide();
}

// Junta o que o site mandou com as mensagens do programa e decide o que mostrar.
void recompor()
{
    json lista = g_site;
    for (const auto& m : cfg_json(CFG_LOCAIS, json::array()))
        lista.push_back(m);
    for (const auto& m : lembretes_financeiro())
        lista.push_back(m);
    for (auto& m : lista)
        if (!m.contains("icone"))
            m["icone"] = icone(m.value("tipo", std::string()));
    std::stable_sort(lista.begin(), lista.end(), [](const json& a, const json& b) { return a.value("em", std::string()) > b.value("em", std::string()); });
    g_lista = lista;

    const auto pendentes = nao_lidas();
    if (g_modo == "caixa") { // histórico aberto: só atualiza
        FilunaPanel::broadcast("mensagens", json::object());
        return;
    }
    if (pendentes.empty())
        return esconder(); // tudo lido: o sino some
    auto vistas = conjunto(CFG_VISTAS);
    for (const auto& m : g_lista) { // a mais nova que ainda não abriu o cartão sozinha
        const std::string k = m.value("chave", std::string());
        if (pendentes.count(k) && !vistas.count(k)) {
            for (const auto& p : pendentes)
                vistas.insert(p);
            gravar_conjunto(CFG_VISTAS, vistas);
            return mostrar("cartao", k);
        }
    }
    if (g_modo != "cartao")
        mostrar("sino");
}

void consultar()
{
    AppConfig* cfg = wxGetApp().app_config;
    const std::string token = cfg != nullptr ? cfg->get("filuna_token") : std::string();
    if (token.empty()) {
        g_site = json::array();
        return recompor();
    }
    if (g_consultando)
        return;
    g_consultando           = true;
    const std::string base  = filuna_site_base();
    const std::string build = FilunaManutencao::build_local();
    std::thread([base, build, token] {
        json     lista = json::array();
        bool     ok    = false;
        Http http = Http::get(base + "/api/slicer/v1/mensagens?build=" + Http::url_encode(build));
        http.tls_verify(true);
        http.timeout_connect(8);
        http.timeout_max(20);
        http.header("Authorization", "Bearer " + token)
            .on_complete([&](std::string corpo, unsigned status) {
                const json doc = status == 200 ? json::parse(corpo, nullptr, false) : json();
                if (doc.is_object() && doc.contains("mensagens") && doc["mensagens"].is_array())
                    lista = doc["mensagens"], ok = true;
            })
            .on_error([](std::string, std::string erro, unsigned status) {
                BOOST_LOG_TRIVIAL(info) << "Filuna mensagens: site indisponível (" << status << " " << erro << ")";
            })
            .perform_sync();
        wxGetApp().CallAfter([lista, ok] {
            g_consultando = false;
            if (ok)
                g_site = lista;
            recompor();
        });
    }).detach();
}

void marcar_lidas(const std::vector<std::string>& chaves)
{
    if (chaves.empty())
        return;
    auto  lidas = conjunto(CFG_LIDAS);
    json  site  = json::array();
    for (const auto& k : chaves) {
        lidas.insert(k);
        if (k.size() > 2 && (k[0] == 'm' || k[0] == 'c' || k[0] == 'r') && k[1] == ':')
            site.push_back(k);
    }
    gravar_conjunto(CFG_LIDAS, lidas);
    // mensagens do programa lidas saem da lista (a atualização volta se ainda estiver pendente)
    json locais = json::array();
    for (const auto& m : cfg_json(CFG_LOCAIS, json::array()))
        if (!lidas.count(m.value("chave", std::string())))
            locais.push_back(m);
    cfg_gravar(CFG_LOCAIS, locais);
    AppConfig* cfg = wxGetApp().app_config;
    const std::string token = cfg != nullptr ? cfg->get("filuna_token") : std::string();
    if (site.empty() || token.empty())
        return;
    const std::string base = filuna_site_base();
    std::thread([base, token, site] {
        Http http = Http::post(base + "/api/slicer/v1/mensagens/lidas");
        http.header("Authorization", "Bearer " + token).header("Content-Type", "application/json")
            .set_post_body(json({{"chaves", site}}).dump())
            .timeout_connect(8).timeout_max(20)
            .on_error([](std::string, std::string erro, unsigned) { BOOST_LOG_TRIVIAL(info) << "Filuna mensagens: marcar lidas: " << erro; })
            .perform_sync();
    }).detach();
}

// "https://…" abre no navegador; "filuna:<ação>" faz a ação no programa.
void abrir_link(const std::string& link)
{
    if (link.rfind("https://", 0) == 0) {
        wxLaunchDefaultBrowser(wxString::FromUTF8(link));
        return;
    }
    if (link == "filuna:reiniciar") {
        json r;
        FilunaManutencao::acao("atualizacao.aplicar", json::object(), r);
        return;
    }
    if (link.rfind("filuna:reconectar:", 0) == 0) {
        // Detetive (2.5.118): botão "Reconectar" do aviso. O clique do cliente faz o mesmo que a ação que já existe
        // "dispositivos.reconectar": refaz a conexão com o código guardado.
        // Só vale para impressora que o programa conhece (conectar não faz nada e devolve o erro quando ela não está
        // mais na lista). Se não der certo, o cliente vê o motivo em vez de clicar e nada acontecer.
        const std::string dev_id = link.substr(18);
        std::string       erro;
        if (dev_id.empty() || dev_id.size() > 128)
            return;
        try {
            const json r = FilunaDispositivos::conectar(dev_id, std::string());
            if (r.is_object() && r.contains("erro") && r["erro"].is_string())
                erro = r["erro"].get<std::string>();
        } catch (const std::exception& e) {
            BOOST_LOG_TRIVIAL(warning) << "Filuna Mensagens: reconectar: " << e.what();
            erro = "Não deu para reconectar agora. Tente de novo daqui a pouco.";
        }
        if (!erro.empty())
            wxMessageBox(Filuna::trw(erro), Filuna::trw("Reconectar"), wxOK | wxICON_WARNING);
        return;
    }
    if (link == "filuna:financeiro")
        return FilunaPanel::open_tab(TAB_ID_FILUNA_SPACE, "financeiro");
    if (link.rfind("filuna:parametricos", 0) == 0 || link.rfind("filuna:ferramentas", 0) == 0)
        return FilunaPanel::open_tab(TAB_ID_FILUNA_PARAM);
    if (link.rfind("filuna:aba:", 0) == 0)
        return FilunaPanel::open_tab(link.substr(11));
}

wxTimer* g_relogio = nullptr;

} // namespace

void iniciar()
{
    if (g_relogio != nullptr)
        return;
    g_relogio = new wxTimer();
    g_relogio->Bind(wxEVT_TIMER, [](wxTimerEvent&) {
        consultar();
        g_relogio->Start(10 * 60 * 1000); // depois da primeira, a cada 10 minutos
    });
    g_relogio->StartOnce(25 * 1000); // a janela principal termina de abrir antes
}

void conta_mudou()
{
    if (g_relogio != nullptr)
        wxGetApp().CallAfter([] { consultar(); });
}

void local(const std::string& chave, const std::string& tipo, const std::string& titulo, const std::string& texto,
           const std::string& botao, const std::string& link)
{
    json locais = cfg_json(CFG_LOCAIS, json::array());
    for (const auto& m : locais)
        if (m.value("chave", std::string()) == chave)
            return; // já está na caixa
    if (conjunto(CFG_LIDAS).count(chave))
        return; // já lida antes
    locais.push_back({{"chave", chave}, {"tipo", tipo}, {"titulo", titulo}, {"texto", texto}, {"botao", botao}, {"link", link}, {"em", agora_iso()}});
    cfg_gravar(CFG_LOCAIS, locais);
    recompor();
}

bool tem_local(const std::string& chave)
{
    for (const auto& m : cfg_json(CFG_LOCAIS, json::array()))
        if (m.is_object() && m.value("chave", std::string()) == chave)
            return true;
    return false;
}

void retirar(const std::string& chave)
{
    json locais = json::array();
    for (const auto& m : cfg_json(CFG_LOCAIS, json::array()))
        if (m.value("chave", std::string()) != chave)
            locais.push_back(m);
    cfg_gravar(CFG_LOCAIS, locais);
    recompor();
}

int total_nao_lidas() { return int(nao_lidas().size()); }

void abrir_caixa()
{
    if (g_lista.empty())
        recompor();
    mostrar("caixa");
}

std::string rotulo_menu() { return Filuna::tr("Minhas mensagens"); } // pt, en e es pelo dicionário das telas

std::optional<json> acao(const std::string& nome, const json& d)
{
    if (nome.rfind("mensagens.", 0) != 0)
        return std::nullopt;
    if (nome == "mensagens.dados") {
        const auto pend  = nao_lidas();
        json       lista = g_lista;
        for (auto& m : lista)
            m["lida"] = !pend.count(m.value("chave", std::string()));
        return json{{"mensagens", lista}, {"nao_lidas", pend.size()}, {"modo", g_modo}, {"destaque", g_destaque},
                    {"idioma", Filuna::ingles() ? "en" : "pt"}};
    }
    if (nome == "mensagens.modo") {
        const std::string modo = d.value("modo", std::string());
        const int         alt  = d.value("altura", 0);
        wxGetApp().CallAfter([modo, alt] {
            if (modo == "fechar") {
                if (nao_lidas().empty())
                    return esconder();
                return mostrar("sino");
            }
            if (modo == "caixa" || modo == "sino" || modo == "cartao") {
                if (modo != g_modo)
                    return mostrar(modo, g_destaque);
                if (g_janela != nullptr)
                    g_janela->moldar(modo, alt);
            }
        });
        return json::object();
    }
    if (nome == "mensagens.lidas") {
        std::vector<std::string> chaves;
        if (d.value("todas", false)) {
            for (const auto& k : nao_lidas())
                chaves.push_back(k);
        } else
            for (const auto& k : d.value("chaves", json::array()))
                if (k.is_string())
                    chaves.push_back(k.get<std::string>());
        wxGetApp().CallAfter([chaves] {
            marcar_lidas(chaves);
            if (g_modo != "caixa")
                recompor();
        });
        return json::object();
    }
    if (nome == "mensagens.abrir") {
        const std::string link = d.value("link", std::string());
        wxGetApp().CallAfter([link] { abrir_link(link); });
        return json::object();
    }
    return json::object();
}

}}} // namespace Slic3r::GUI::FilunaMensagens
