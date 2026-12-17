#include "FilunaVerificacao.hpp"

#include "FilunaDispositivos.hpp"
#include "FilunaPanel.hpp"
#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "libslic3r/AppConfig.hpp"

#include <atomic>
#include <chrono>
#include <string>
#include <thread>

#include <boost/log/trivial.hpp>

#include <wx/dialog.h>
#include <wx/sizer.h>
#include <wx/utils.h>

namespace Slic3r { namespace GUI { namespace FilunaVerificacao {

using json = nlohmann::json;

namespace {

const char* const VAR_DE_TESTE = "FILUNA_VERIFICACAO";
std::atomic<bool> g_procurando{false};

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

bool precisa_atencao(const json& r)
{
    for (const auto& i : r.value("impressoras", json::array()))
        if (i.value("estado", std::string()) != "ok")
            return true;
    return false;
}

// Verifica fora da linha da tela; o resultado vai para a janela (se aberta) e abre a janela quando algo precisa do cliente.
void verificar_em_segundo_plano(bool abrir_se_preciso)
{
    if (g_procurando.exchange(true))
        return;
    std::thread([abrir_se_preciso] {
        json r;
        try {
            r = FilunaDispositivos::verificar_conexoes();
        } catch (const std::exception& e) {
            BOOST_LOG_TRIVIAL(warning) << "Filuna Verificação: " << e.what();
            r = {{"impressoras", json::array()}, {"erro", e.what()}};
        }
        g_procurando = false;
        wxGetApp().CallAfter([r, abrir_se_preciso] {
            FilunaPanel::broadcast("verificacao.resultado", r);
            const bool forcar = [] { wxString v; return wxGetEnv(VAR_DE_TESTE, &v) && v == "1"; }();
            if (abrir_se_preciso && (forcar || precisa_atencao(r))) {
                BOOST_LOG_TRIVIAL(info) << "Filuna Verificação: impressora precisa de atenção; abrindo a janela";
                abrir_janela();
            }
        });
    }).detach();
}

} // namespace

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
    if (nome == "verificacao.atualizar")
        return FilunaDispositivos::atualizar_endereco(d.value("dev_id", std::string()), d.value("ip", std::string()));
    if (nome == "verificacao.codigo") {
        const std::string codigo = d.value("codigo", std::string());
        if (codigo.empty())
            return json{{"erro", "Digite o código."}};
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
