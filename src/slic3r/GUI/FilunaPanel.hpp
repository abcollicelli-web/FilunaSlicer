#pragma once

// Filuna screens (Dispositivo, Calibração, Meu espaço and the sidebar footer) are pages under
// resources/web/filuna/ shown in a WebView. The account data comes from filuna3d.com; everything the
// page needs from the slicer itself (presets, slice result, calibration, tabs) goes through the bridge
// handled here: the page posts {"filuna":1,"id","acao","dados"} and gets Filuna._resposta(id, ok, dados).

#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>
#include <wx/panel.h>
#include <wx/timer.h>
#include <wx/string.h>
#include <wx/webview.h>

namespace Slic3r {
class Preset;
namespace GUI {
class PartPlate;

// O perfil de filamento que a peça da mesa atual usa (a entrada da extrusora dela), não o aberto para edição.
// Índice (0..) do filamento do projeto que a primeira peça da mesa atual usa.
int           filuna_indice_da_peca();
const Preset& filuna_filamento_da_peca();
// Mesas que entram no resumo do fatiamento (tempo, peso e preço): a mesa aberta ou, com "Todas as placas" escolhido na
// Visualização, todas as que têm peça e já foram fatiadas. Vazio = ainda não fatiado. com_peca recebe quantas mesas têm
// peça quando a conta é de todas (0 quando é de uma só).
std::vector<PartPlate*> filuna_mesas_do_resumo(int* com_peca = nullptr);

// Base of the site for the Slicer API (/api/slicer/v1/...): "https://filuna3d.com", or, to test a package
// against a site that is not published, the FILUNA_SITE_TESTE environment variable when it is http://127.0.0.1,
// http://localhost (optionally with a port) or https://<sub>.filuna3d.com. Any other value is ignored. Login and
// OAuth do not use this.
std::string filuna_site_base();

class FilunaPanel : public wxPanel
{
public:
    // page: file name under resources/web/filuna/, e.g. "dispositivo.html".
    FilunaPanel(wxWindow* parent, const std::string& page);
    ~FilunaPanel() override = default;

    bool Show(bool show = true) override;

    // Calls Filuna._evento(name, data) in the page.
    void send_event(const std::string& name, const nlohmann::json& data = nlohmann::json::object());

    // One Filuna account for the whole program: called whenever the device token changes (login or logout in
    // the home page or in any Filuna page). Every page gets the "conta" event and the home page is told too.
    static void account_changed(const std::string& token, const FilunaPanel* source = nullptr);

    // Opens a tab and, for Meu espaço, one of its sections ("estoque", "loja"…). The section is also kept until
    // the page asks for it ("secao.pendente"), so it works when the page is built only now.
    static void open_tab(const std::string& tab, const std::string& section = std::string());

    // Sends an event to every Filuna page (e.g. "preferencias" after the Preferences dialog closes).
    static void broadcast(const std::string& name, const nlohmann::json& data = nlohmann::json::object());

private:
    void create_browser();
    void on_script_message(wxWebViewEvent& evt);
    void reply(const std::string& id, bool ok, const nlohmann::json& data);
    nlohmann::json handle(const std::string& action, const nlohmann::json& data);
    bool tela_admin_aberta() const; // Filuna Slicer Admin: a página aberta agora é a admin.html do programa

    std::unique_ptr<wxTimer> m_estado_timer; // estado ao vivo dos cards de Dispositivos
    wxWebView*  m_browser{nullptr};
    wxString    m_url;
    bool        m_reset_on_show{false};
};

// Aplica nos filamentos da Preparação as cores gravadas no 3MF de um paramétrico (antes de carregar a peça).
// Devolve true se o arquivo era de paramétrico (tinha as cores).
bool filuna_aplicar_cores_do_arquivo(const std::string& caminho);

}} // namespace Slic3r::GUI
