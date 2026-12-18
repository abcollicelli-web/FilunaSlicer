#include "FilunaPrimeiraAbertura.hpp"

#include "FilunaIdioma.hpp"
#include "FilunaPanel.hpp"
#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "MsgDialog.hpp"
#include "libslic3r/AppConfig.hpp"
#include "libslic3r/Utils.hpp"
#include "slic3r/Filuna/FilunaPaises.hpp"

#include <stdexcept>
#include <string>

#include <boost/algorithm/string/case_conv.hpp>
#include <boost/log/trivial.hpp>

#include <wx/dialog.h>
#include <wx/sizer.h>
#include <wx/utils.h>

namespace Slic3r { namespace GUI { namespace FilunaPrimeiraAbertura {

namespace {

using json = nlohmann::json;

const char* const CHAVE        = "filuna_primeira_abertura"; // "pendente" ou "feita"
const char* const PENDENTE     = "pendente";
const char* const FEITA        = "feita";
const char* const VAR_DE_TESTE = "FILUNA_PRIMEIRA_ABERTURA";

void marcar(const char* valor)
{
    AppConfig* cfg = wxGetApp().app_config;
    if (cfg == nullptr || cfg->get(CHAVE) == valor)
        return;
    cfg->set(CHAVE, valor);
    cfg->save();
}

// País sugerido: o da região do Windows ("es-ar" -> AR) quando é um dos 13; senão, pelo idioma do programa.
std::string pais_sugerido(const std::string& regiao, const std::string& idioma)
{
    const std::string r   = boost::algorithm::to_upper_copy(regiao);
    const size_t      sep = r.find_first_of("-_");
    if (sep != std::string::npos) {
        if (const Filuna::Pais* p = Filuna::pais(r.substr(sep + 1, 2)))
            return p->codigo;
    }
    return idioma == "en" ? "US" : idioma == "es" ? "ES" : "BR";
}

std::string titulo(const std::string& idioma)
{
    if (idioma == "es")
        return "Bienvenido a Filuna";
    if (idioma == "en")
        return "Welcome to Filuna";
    return "Bem-vindo ao Filuna";
}

class Janela;
Janela* g_janela = nullptr;

// A tela de primeira abertura numa janela própria, por cima da principal (como o cartão das Novidades).
class Janela : public wxDialog
{
public:
    Janela()
        : wxDialog(wxGetApp().mainframe, wxID_ANY, wxString::FromUTF8(titulo(Filuna::idioma())), wxDefaultPosition,
                   wxGetApp().mainframe->FromDIP(wxSize(960, 680)), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    {
        SetBackgroundColour(wxColour(0xED, 0xEB, 0xE7));
        auto* sizer = new wxBoxSizer(wxVERTICAL);
        sizer->Add(new FilunaPanel(this, "primeira-abertura.html"), 1, wxEXPAND);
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

    // Fechar no X sem escolher o país não conta como respondida: a tela volta na próxima abertura (17/12/2026).
    // Quem já tinha país guardado (ou abriu pelo selo do menu para trocar) fica como respondido.
    void fechar()
    {
        if (m_fechando)
            return;
        m_fechando = true;
        if (Filuna::pais(wxGetApp().app_config->get("filuna_pais")) != nullptr)
            marcar(FEITA);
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

// "primeira.salvar": grava país (e a moeda dele) e idioma; fecha a janela e, se o idioma mudou, recria o programa.
json salvar(const json& dados)
{
    const std::string   codigo = dados.value("pais", std::string());
    const std::string   idioma = dados.value("idioma", std::string());
    const Filuna::Pais* p      = Filuna::pais(codigo);
    const std::string   alvo   = Filuna::idioma_do_programa(idioma);
    if (p == nullptr || alvo.empty())
        throw std::runtime_error("País ou idioma desconhecido.");
    AppConfig* cfg = wxGetApp().app_config;
    if (cfg == nullptr || !Filuna::escolher_pais(p->codigo))
        throw std::runtime_error("Não deu para salvar agora.");
    // O cliente escolheu o idioma: a região da conta não troca mais sozinha (FilunaIdioma regiao_da_conta).
    cfg->set("filuna_idioma_auto", "");
    cfg->set(CHAVE, FEITA);
    cfg->save();
    BOOST_LOG_TRIVIAL(info) << "Filuna: primeira abertura: país " << p->codigo << ", moeda " << p->moeda << ", idioma " << alvo;
    const bool trocar = Filuna::idioma_das_telas(cfg->get("language")) != idioma;
    // O idioma novo vale na próxima abertura. Trocar com o programa aberto (recreate_GUI) logo depois de fechar esta
    // janela derrubava o programa (teste de 17/12/2026 no Linux): aqui só grava e avisa.
    if (trocar) {
        cfg->set("language", alvo);
        cfg->save();
    }
    wxGetApp().CallAfter([trocar, idioma] {
        if (g_janela != nullptr)
            g_janela->fechar();
        if (trocar && wxGetApp().mainframe != nullptr) {
            const char* texto = idioma == "es" ? "¡Listo! El nuevo idioma aparece la próxima vez que abras Filuna."
                              : idioma == "en" ? "All set! The new language shows up the next time you open Filuna."
                                               : "Pronto! O novo idioma aparece na próxima vez que você abrir o Filuna.";
            MessageDialog dlg(wxGetApp().mainframe, wxString::FromUTF8(texto), "Filuna", wxOK | wxICON_INFORMATION);
            dlg.ShowModal();
        }
    });
    return json{{"ok", true}, {"pais", p->codigo}, {"moeda", p->moeda}, {"idioma", idioma}};
}

} // namespace

void ao_abrir(bool /*instalacao_nova*/)
{
    AppConfig* cfg = wxGetApp().app_config;
    if (cfg == nullptr)
        return;
    // 17/12/2026 (pedido do Anderson): a tela aparece uma vez para todos, clientes novos e antigos, até o país ser
    // escolhido nela. Depois fica só o selo de país e moeda no pé do menu (FilunaTrilho), que abre a mesma janela.
    if (!wxGetEnv(VAR_DE_TESTE, nullptr)) {
        if (cfg->get(CHAVE) == FEITA)
            return;
        // Fica pendente até a resposta: se o programa fechar antes, a tela volta na próxima abertura.
        marcar(PENDENTE);
    }
    abrir_janela();
}

void abrir() { abrir_janela(); }

std::optional<json> acao(const std::string& nome, const json& dados)
{
    if (nome == "primeira.dados") {
        const std::string idioma = Filuna::idioma();
        const std::string regiao = Filuna::regiao_windows();
        return json{{"idioma", idioma},
                    // quem já escolheu um país (ou recebeu da conta) vê ele marcado
                    {"pais_sugerido", Filuna::pais(wxGetApp().app_config->get("filuna_pais")) != nullptr
                                          ? wxGetApp().app_config->get("filuna_pais") : pais_sugerido(regiao, idioma)},
                    {"regiao_windows", regiao},
                    {"fuso_windows", Filuna::fuso_windows()}};
    }
    if (nome == "primeira.salvar")
        return salvar(dados);
    if (nome == "primeira.fechar") {
        if (g_janela != nullptr)
            g_janela->CallAfter([] {
                if (g_janela != nullptr)
                    g_janela->fechar();
            });
        return json::object();
    }
    return std::nullopt;
}

}}} // namespace Slic3r::GUI::FilunaPrimeiraAbertura
