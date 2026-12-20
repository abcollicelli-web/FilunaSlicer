#include "FilunaVerificacao.hpp"

#include "FilunaDispositivos.hpp"
#include "FilunaPanel.hpp"
#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "libslic3r/AppConfig.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <boost/log/trivial.hpp>

#include <wx/dialog.h>
#include <wx/sizer.h>
#include <wx/timer.h>
#include <wx/utils.h>

namespace Slic3r { namespace GUI { namespace FilunaVerificacao {

using json = nlohmann::json;

namespace {

const char* const VAR_DE_TESTE = "FILUNA_VERIFICACAO";
std::atomic<bool> g_procurando{false};
// Sobe quando o cliente atualiza um endereço ou salva um código: uma conferência que começou antes disso traz o estado
// velho ("mudou de endereço" de novo) e é descartada e refeita.
std::atomic<int> g_geracao{0};

class Janela;
Janela* g_janela = nullptr;

class Janela : public wxDialog
{
public:
    Janela()
        : wxDialog(wxGetApp().mainframe, wxID_ANY, "Filuna", wxDefaultPosition, wxGetApp().mainframe->FromDIP(wxSize(640, 640)),
                   wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    {
        SetBackgroundColour(wxColour(0xED, 0xEB, 0xE7));
        auto* sizer = new wxBoxSizer(wxVERTICAL);
        sizer->Add(new FilunaPanel(this, "verificacao.html"), 1, wxEXPAND);
        SetSizer(sizer);
        Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent&) { fechar(); });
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

// Problemas que o cliente já viu nesta abertura do programa ("dev_id|estado"): a conferência de tempos em tempos só
// abre a janela de novo quando aparece um problema diferente.
std::set<std::string> g_avisados;

// Devolve os problemas ainda não mostrados (com so_novos) ou todos.
std::vector<std::string> problemas(const json& r, bool so_novos)
{
    std::vector<std::string> v;
    for (const auto& i : r.value("impressoras", json::array())) {
        const std::string e = i.value("estado", std::string());
        if (e == "ok")
            continue;
        const std::string chave = i.value("dev_id", std::string()) + "|" + e;
        if (!so_novos || !g_avisados.count(chave))
            v.push_back(chave);
    }
    return v;
}

// Verifica fora da linha da tela; o resultado vai para a janela (se aberta) e abre a janela quando algo precisa do cliente.
void verificar_em_segundo_plano(bool abrir_se_preciso, bool so_novos = false)
{
    if (g_procurando.exchange(true))
        return;
    const json agora = FilunaDispositivos::acesso_agora(); // linha da tela: conexões vivas e códigos em memória
    const int  geracao = g_geracao.load();
    std::thread([abrir_se_preciso, so_novos, agora, geracao] {
        json r;
        try {
            r = FilunaDispositivos::verificar_conexoes(agora);
        } catch (const std::exception& e) {
            BOOST_LOG_TRIVIAL(warning) << "Filuna Verificação: " << e.what();
            r = {{"impressoras", json::array()}, {"erro", e.what()}};
        }
        g_procurando = false;
        wxGetApp().CallAfter([r, abrir_se_preciso, so_novos, geracao] {
            if (geracao != g_geracao.load()) { // o cliente mudou algo no meio: confere de novo com o estado novo
                verificar_em_segundo_plano(abrir_se_preciso, so_novos);
                return;
            }
            FilunaPanel::broadcast("verificacao.resultado", r);
            const bool forcar = [] { wxString v; return wxGetEnv(VAR_DE_TESTE, &v) && v == "1"; }();
            const std::vector<std::string> novos = problemas(r, so_novos);
            if (abrir_se_preciso && (forcar || !novos.empty())) {
                BOOST_LOG_TRIVIAL(info) << "Filuna Verificação: impressora precisa de atenção (" << novos.size() << "); abrindo a janela";
                g_avisados.insert(novos.begin(), novos.end());
                abrir_janela();
            }
        });
    }).detach();
}

} // namespace

bool rodando() { return g_procurando.load(); }

void ao_abrir()
{
    wxString v;
    if (wxGetEnv(VAR_DE_TESTE, &v) && v == "0")
        return;
    // Espera o programa terminar de abrir e as impressoras conectarem sozinhas antes de testar.
    std::thread([] {
        std::this_thread::sleep_for(std::chrono::seconds(20));
        wxGetApp().CallAfter([] { verificar_em_segundo_plano(true); });
    }).detach();
    // Depois confere de novo a cada FILUNA_VERIFICACAO_INTERVALO segundos (padrão 5 min) com o programa aberto: IP que
    // mudou ou código que caiu aparece na hora, sem fechar e abrir o Filuna; a janela só abre quando o problema é novo.
    // O relógio é da janela principal e para quando ela é destruída.
    long intervalo = 300;
    if (wxString iv; wxGetEnv("FILUNA_VERIFICACAO_INTERVALO", &iv))
        iv.ToLong(&intervalo);
    intervalo = std::max(30L, intervalo);
    if (MainFrame* mf = wxGetApp().mainframe; mf != nullptr) {
        auto* relogio = new wxTimer(mf);
        mf->Bind(wxEVT_TIMER, [](wxTimerEvent&) { verificar_em_segundo_plano(true, true); }, relogio->GetId());
        mf->Bind(wxEVT_DESTROY, [relogio, mf](wxWindowDestroyEvent& e) {
            if (e.GetEventObject() == mf)
                relogio->Stop();
            e.Skip();
        });
        relogio->Start(int(intervalo * 1000));
    }
}

std::optional<json> acao(const std::string& nome, const json& d)
{
    if (nome == "verificacao.dados") {
        json r       = FilunaDispositivos::verificacao_ultima();
        r["procurando"] = g_procurando.load();
        return r;
    }
    if (nome == "verificacao.procurar") {
        verificar_em_segundo_plano(false);
        return json{{"procurando", true}};
    }
    if (nome == "verificacao.atualizar") {
        ++g_geracao;
        return FilunaDispositivos::atualizar_endereco(d.value("dev_id", std::string()), d.value("ip", std::string()));
    }
    if (nome == "verificacao.codigo") {
        const std::string codigo = d.value("codigo", std::string());
        if (codigo.empty())
            return json{{"erro", "Digite o código."}};
        ++g_geracao;
        return FilunaDispositivos::conectar(d.value("dev_id", std::string()), codigo);
    }
    if (nome == "verificacao.fechar") {
        if (g_janela != nullptr)
            g_janela->CallAfter([] {
                if (g_janela != nullptr)
                    g_janela->fechar();
            });
        return json::object();
    }
    return std::nullopt;
}

}}} // namespace Slic3r::GUI::FilunaVerificacao
