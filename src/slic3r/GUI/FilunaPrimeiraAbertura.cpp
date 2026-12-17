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
#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/log/trivial.hpp>
#include <boost/system/error_code.hpp>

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

// As telas guardam dados em <data_dir>/filuna/local (ponte.js "armazem"): se há algo lá, alguém já usou o Filuna aqui.
bool ha_dados_locais()
{
    namespace fs = boost::filesystem;
    boost::system::error_code ec;
    const fs::path            pasta = fs::path(data_dir()) / "filuna" / "local";
    if (!fs::is_directory(pasta, ec))
        return false;
    return fs::directory_iterator(pasta, ec) != fs::directory_iterator();
}

// Sinal de uso anterior: país ou moeda já escolhidos, moeda vinda da conta, login feito ou dados das telas.
bool ja_usado(const AppConfig& cfg)
{
    for (const char* chave : {"filuna_pais", "filuna_moeda", "filuna_conta_moeda", "filuna_conta_regiao", "filuna_token"})
        if (!cfg.get(chave).empty())
            return true;
    return ha_dados_locais();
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
                   wxGetApp().mainframe->FromDIP(wxSize(760, 780)), wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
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

    // Fechar de qualquer jeito (Continuar ou o X) conta como respondida: a tela não volta.
    void fechar()
    {
        if (m_fechando)
            return;
        m_fechando = true;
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

void ao_abrir(bool instalacao_nova)
{
    AppConfig* cfg = wxGetApp().app_config;
    if (cfg == nullptr)
        return;
    const bool teste = wxGetEnv(VAR_DE_TESTE, nullptr);
    if (!teste) {
        const std::string marca = cfg->get(CHAVE);
        if (marca == FEITA)
            return;
        // Quem já usava (havia configuração antes) e nunca recebeu a marca não vê nada; nada é gravado para ele.
        if (marca.empty() && !instalacao_nova)
            return;
        if (ja_usado(*cfg))
            return;
        // Fica pendente até a resposta: se o programa fechar antes, a tela volta na próxima abertura.
        marcar(PENDENTE);
    }
    abrir_janela();
}

std::optional<json> acao(const std::string& nome, const json& dados)
{
    if (nome == "primeira.dados") {
        const std::string idioma = Filuna::idioma();
        const std::string regiao = Filuna::regiao_windows();
        return json{{"idioma", idioma},
                    {"pais_sugerido", pais_sugerido(regiao, idioma)},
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
