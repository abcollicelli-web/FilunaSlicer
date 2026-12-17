#include "FilunaAutoajuda.hpp"
#include "FilunaIdioma.hpp"

#include "GUI_App.hpp"
#include "ImGuiWrapper.hpp"
#include "libslic3r/AppConfig.hpp"
#include "libslic3r/Utils.hpp"

#include <boost/filesystem.hpp>
#include <wx/display.h>
#include <wx/image.h>
#include <wx/popupwin.h>
#include <wx/sizer.h>
#include <wx/statbmp.h>
#include <wx/stattext.h>
#include <wx/timer.h>
#include <wx/weakref.h>
#include <wx/log.h>
#include <wx/menu.h>
#include <wx/translation.h>
#include <wx/utils.h>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <mutex>

#include <imgui/imgui.h>
#include <imgui/imgui_internal.h>

#if defined(__WXMSW__)
#include <wx/msw/wrapwin.h>
#elif defined(__WXGTK__)
#include <gtk/gtk.h>
#endif

namespace Slic3r { namespace GUI { namespace FilunaAutoajuda {

namespace {

struct Partes
{
    std::string titulo, oque, efeito;
};

// Textos de um idioma: o cartão pronto (título, o que faz, efeito) e as partes separadas (cartão com imagem).
struct Banco
{
    std::map<std::string, wxString> textos;
    std::map<std::string, Partes>   partes;
};

// Arquivo do idioma do programa: pt_BR.json, en_US.json ou es_ES.json (mesmas chaves). Sem o arquivo do idioma, o
// português. Cada idioma é lido uma vez; o idioma pode mudar com o programa aberto (a janela é refeita).
const Banco& banco()
{
    static std::map<std::string, Banco> por_idioma;
    static std::mutex                   trava;
    const std::string                   id = Filuna::idioma();
    std::lock_guard<std::mutex>         lk(trava);
    const auto                          achou = por_idioma.find(id);
    if (achou != por_idioma.end())
        return achou->second;
    Banco& b = por_idioma[id];
    try {
        const boost::filesystem::path pasta = boost::filesystem::path(resources_dir()) / "filuna" / "autoajuda";
        const char*                   nome  = id == "en" ? "en_US.json" : id == "es" ? "es_ES.json" : "pt_BR.json";
        boost::system::error_code     ec;
        boost::filesystem::path       p = pasta / nome;
        if (!boost::filesystem::exists(p, ec))
            p = pasta / "pt_BR.json";
        boost::nowide::ifstream in(p.string());
        const nlohmann::json    j = nlohmann::json::parse(in, nullptr, false);
        if (!j.is_object())
            return b;
        for (auto it = j.begin(); it != j.end(); ++it) {
            if (!it.value().is_object())
                continue;
            const std::string titulo = it.value().value("titulo", std::string()), oque = it.value().value("oque", std::string()),
                              efeito = it.value().value("efeito", std::string());
            if (titulo.empty() || oque.empty())
                continue;
            std::string t = titulo + "\n\n" + oque;
            if (!efeito.empty())
                t += "\n\n" + efeito;
            b.textos[it.key()] = wxString::FromUTF8(t);
            b.partes[it.key()] = {titulo, oque, efeito};
        }
    } catch (const std::exception&) {}
    return b;
}

const std::map<std::string, wxString>& cartoes() { return banco().textos; }
const std::map<std::string, Partes>&   partes_m() { return banco().partes; }

// ---- cartão (o desenho do cartão de parâmetro: imagem quando houver, título vinho, texto) ----
std::string sem_indice(const std::string& k) { return k.substr(0, k.find('#')); }

// Só parâmetros têm ilustração; as chaves da interface ("aba:...", "barra:...") não viram nome de arquivo.
boost::filesystem::path imagem_de(const std::string& chave)
{
    if (chave.empty() || chave.find_first_of(":|/\\ ") != std::string::npos)
        return {};
    return boost::filesystem::path(resources_dir()) / "filuna" / "autoajuda" / "img" / (chave + ".png");
}

bool tem_imagem(const boost::filesystem::path& img)
{
    boost::system::error_code ec;
    return !img.empty() && boost::filesystem::exists(img, ec);
}

class Cartao : public wxPopupWindow
{
public:
    // extra: a dica de sempre do controle (nome do perfil escolhido, atalho), mostrada embaixo quando diz outra coisa.
    Cartao(wxWindow* pai, const Partes& p, const boost::filesystem::path& img, const wxString& extra)
        : wxPopupWindow(pai, wxBORDER_SIMPLE)
    {
        SetBackgroundColour(wxColour(255, 253, 249));
        const int larg = FromDIP(300), m = FromDIP(12);
        auto*     s    = new wxBoxSizer(wxVERTICAL);
        wxImage   im;
        if (tem_imagem(img)) {
            wxLogNull sem_aviso;
            if (im.LoadFile(wxString::FromUTF8(img.string()), wxBITMAP_TYPE_PNG) && im.IsOk()) {
                im.Rescale(larg, larg * im.GetHeight() / std::max(1, im.GetWidth()), wxIMAGE_QUALITY_HIGH);
                s->Add(new wxStaticBitmap(this, wxID_ANY, wxBitmap(im)), 0, wxLEFT | wxRIGHT | wxTOP, m);
            }
        }
        auto* t = new wxStaticText(this, wxID_ANY, wxString::FromUTF8(p.titulo));
        t->SetFont(t->GetFont().Bold().Scaled(1.15f));
        t->SetForegroundColour(wxColour(179, 18, 79));
        t->Wrap(larg);
        s->Add(t, 0, wxLEFT | wxRIGHT | wxTOP, m);
        std::string corpo = p.oque;
        if (!p.efeito.empty())
            corpo += "\n\n" + p.efeito;
        auto* c = new wxStaticText(this, wxID_ANY, wxString::FromUTF8(corpo));
        c->SetForegroundColour(wxColour(60, 55, 50));
        c->Wrap(larg);
        s->Add(c, 0, extra.empty() ? wxALL : (wxLEFT | wxRIGHT | wxTOP), m);
        if (!extra.empty()) {
            auto* x = new wxStaticText(this, wxID_ANY, extra);
            x->SetForegroundColour(wxColour(120, 112, 104));
            x->Wrap(larg);
            s->Add(x, 0, wxALL, m);
        }
        SetSizerAndFit(s);
    }
};

// O cartão pedido: o texto, a imagem e a dica de sempre. Um cartão por vez no programa inteiro.
struct Pedido
{
    Partes                  partes;
    boost::filesystem::path img;
    wxString                extra;
};

wxWeakRef<wxWindow> g_alvo;   // controle sob o mouse (cartão de controle)
Pedido              g_pedido;
wxWeakRef<Cartao>   g_cartao; // fraco: o cartão some junto se a janela dona dele fechar antes
wxRect              g_menu;        // área do menu aberto (cartão de menu); vazia no cartão de controle
std::string         g_menu_chave;  // chave do item de menu cujo cartão está pedido ou aberto
bool                g_menu_sub = false;  // o item tem submenu: o cartão vai para o lado de fora (esquerda) e sai quando ele abre
wxMenu*             g_sub_aberto = nullptr; // submenu aberto agora (só para comparar, nunca usado para acessar o menu)

wxTimer& vigia_menu();

void esconder()
{
    if (Cartao* c = g_cartao.get())
        c->Destroy();
    g_cartao = nullptr;
    g_menu = wxRect();
    g_menu_chave.clear();
    g_menu_sub = false;
}

bool mouse_dentro(wxWindow* w)
{
    return w != nullptr && w->IsShownOnScreen() && w->GetScreenRect().Contains(wxGetMousePosition());
}

wxRect area_da_tela(const wxPoint& p)
{
    const int d = wxDisplay::GetFromPoint(p);
    return wxDisplay(d == wxNOT_FOUND ? 0 : static_cast<unsigned>(d)).GetClientArea();
}

// Mostra g_pedido ao lado do mouse, sobre o controle w (mesma posição do cartão de parâmetro).
void mostrar_no_controle(wxWindow* w)
{
    wxWindow* janela = wxGetTopLevelParent(w);
    if (janela == nullptr || !janela->IsShownOnScreen())
        return;
    esconder();
    g_cartao       = new Cartao(janela, g_pedido.partes, g_pedido.img, g_pedido.extra);
    wxPoint      p = wxGetMousePosition() + wxPoint(w->FromDIP(14), w->FromDIP(18));
    const wxSize t = g_cartao->GetSize();
    const wxRect a = area_da_tela(p);
    if (p.x + t.x > a.GetRight())
        p.x = std::max(a.GetLeft(), a.GetRight() - t.x);
    if (p.y + t.y > a.GetBottom())
        p.y = std::max(a.GetTop(), wxGetMousePosition().y - t.y - w->FromDIP(10));
    g_cartao->Position(p, wxSize(0, 0));
    g_cartao->Show();
}

wxTimer& relogio()
{
    static wxTimer* t = [] {
        auto* r = new wxTimer();
        r->Bind(wxEVT_TIMER, [](wxTimerEvent&) {
            wxWindow* w = g_alvo.get();
            if (w == nullptr || !ligada() || !mouse_dentro(w))
                return;
            mostrar_no_controle(w);
        });
        return r;
    }();
    return *t;
}

void sem_dica(wxWindow* w)
{
    w->UnsetToolTip();
    for (wxWindow* f : w->GetChildren())
        sem_dica(f);
}

// Campo de parâmetro com ilustração (como antes): a dica simples sai e o cartão aparece ao parar o mouse.
void prender(wxWindow* raiz, wxWindow* w, const std::string& chave)
{
    w->Bind(wxEVT_ENTER_WINDOW, [raiz, chave](wxMouseEvent& e) {
        e.Skip();
        if (!ligada())
            return;
        sem_dica(raiz); // o campo pode ter posto a dica de novo ao mudar o valor
        if (g_alvo.get() != raiz || g_cartao.get() == nullptr) {
            const auto it = partes_m().find(chave);
            if (it == partes_m().end())
                return;
            esconder();
            g_pedido = {it->second, imagem_de(chave), wxString()};
            g_alvo   = raiz;
            relogio().StartOnce(450);
        }
    });
    w->Bind(wxEVT_LEAVE_WINDOW, [raiz](wxMouseEvent& e) {
        e.Skip();
        if (mouse_dentro(raiz))
            return; // passou para uma parte de dentro do mesmo campo
        relogio().Stop();
        if (g_alvo.get() == raiz) {
            esconder();
            g_alvo = nullptr;
        }
    });
    w->Bind(wxEVT_LEFT_DOWN, [](wxMouseEvent& e) {
        e.Skip();
        relogio().Stop();
        esconder();
    });
    for (wxWindow* f : w->GetChildren())
        prender(raiz, f, chave);
}

// Aba, botão, menu lateral ou opção das Configurações: o mesmo cartão do parâmetro. A dica de sempre do pedaço sob o
// mouse sai enquanto o mouse está em cima (ela aparece embaixo do cartão quando diz outra coisa) e volta ao sair.
void prender_dica(wxWindow* raiz, wxWindow* w, std::shared_ptr<std::function<std::string()>> chave)
{
    auto original = std::make_shared<wxString>();
    auto tirada   = std::make_shared<bool>(false);
    w->Bind(wxEVT_ENTER_WINDOW, [raiz, w, chave, original, tirada](wxMouseEvent& e) {
        e.Skip();
        if (!ligada())
            return; // desligada: nada muda, fica a dica de sempre
        const std::string k  = (*chave)();
        const auto        it = partes_m().find(k);
        if (k.empty() || it == partes_m().end())
            return;
        const wxString atual = w->GetToolTipText();
        if (!atual.empty()) {
            *original = atual;
            *tirada   = true;
            w->UnsetToolTip(); // no Windows a dica só some se for tirada (mesmo cuidado do PresetComboBox)
        } else if (!*tirada)
            original->clear();
        if (g_alvo.get() == raiz && (g_cartao.get() != nullptr || relogio().IsRunning()))
            return; // já é o cartão deste controle
        esconder();
        wxString       extra = *original;
        const wxString corpo = wxString::FromUTF8(it->second.titulo + "\n" + it->second.oque + "\n" + it->second.efeito);
        if (!extra.empty() && corpo.Lower().Find(extra.Lower()) != wxNOT_FOUND)
            extra.clear();
        g_pedido = {it->second, imagem_de(k), extra};
        g_alvo   = raiz;
        relogio().StartOnce(450);
    });
    w->Bind(wxEVT_LEAVE_WINDOW, [raiz, w, original, tirada](wxMouseEvent& e) {
        e.Skip();
        if (*tirada) {
            // Devolve a dica deste pedaço, a não ser que o programa já tenha posto outra no lugar.
            if (w->GetToolTipText().empty() && !original->empty())
                w->SetToolTip(*original);
            *tirada = false;
        }
        if (mouse_dentro(raiz))
            return; // passou para uma parte de dentro do mesmo controle
        if (g_alvo.get() == raiz) {
            relogio().Stop();
            esconder();
            g_alvo = nullptr;
        }
    });
    w->Bind(wxEVT_LEFT_DOWN, [](wxMouseEvent& e) {
        e.Skip();
        relogio().Stop();
        esconder();
    });
}

void prender_dica_arvore(wxWindow* raiz, wxWindow* w, std::shared_ptr<std::function<std::string()>> chave)
{
    prender_dica(raiz, w, chave);
    for (wxWindow* f : w->GetChildren())
        prender_dica_arvore(raiz, f, chave);
}

// ---- menus da barra de cima ----
// "Novo projeto" -> "novo projeto": sem &, sem atalho, sem reticências, minúsculas.
std::string normalizar(const wxString& rotulo)
{
    wxString t = wxStripMenuCodes(rotulo, wxStrip_All);
    t.Trim(true).Trim(false);
    while (!t.empty() && (t.Last() == '.' || t.Last() == wxUniChar(0x2026)))
        t.RemoveLast();
    t.Trim(true);
    return std::string(t.Lower().utf8_str());
}

// Rótulo do item (no idioma do programa) -> chave "barra:<texto original>[|contexto]". Sai das próprias chaves do
// banco: o texto original passa pela tradução do OrcaSlicer (_L) e pela das telas Filuna (Filuna::trw).
const std::map<std::string, std::string>& rotulos()
{
    static std::map<std::string, std::map<std::string, std::string>> por_idioma;
    std::map<std::string, std::string>& m = por_idioma[Filuna::idioma()];
    if (!m.empty())
        return m;
    for (const auto& [chave, p] : partes_m()) {
        if (chave.rfind("barra:", 0) != 0)
            continue;
        std::string       msgid = chave.substr(6), contexto;
        const std::size_t barra = msgid.find('|');
        if (barra != std::string::npos) {
            contexto = msgid.substr(barra + 1);
            msgid    = msgid.substr(0, barra);
        }
        const wxString id = wxString::FromUTF8(msgid);
        const wxString tr = contexto.empty() ? wxGetTranslation(id) : wxGetTranslation(id, wxEmptyString, wxString::FromUTF8(contexto));
        m.emplace(normalizar(tr), chave);
        m.emplace(normalizar(Filuna::trw(msgid)), chave);
        m.emplace(normalizar(id), chave);
    }
    m.erase(std::string());
    return m;
}

// Itens com rótulo que muda (Novidades com o número de novas, Sobre com o nome do programa): chave pelo id do item.
std::map<int, std::string>& marcados()
{
    static std::map<int, std::string> m;
    return m;
}

// Retângulo do menu aberto sob o mouse, para o cartão ficar ao lado sem cobrir os itens. Vazio quando não dá para saber
// (por exemplo, navegando pelo teclado): aí não aparece cartão.
wxRect retangulo_do_menu(wxMenu* menu)
{
    const wxPoint mouse = wxGetMousePosition();
#if defined(__WXMSW__)
    (void) menu;
    POINT pt{mouse.x, mouse.y};
    HWND  h = ::WindowFromPoint(pt);
    wchar_t classe[16] = {0};
    if (h != nullptr && ::GetClassNameW(h, classe, 15) > 0 && std::wstring(classe) == L"#32768") {
        RECT r;
        if (::GetWindowRect(h, &r))
            return wxRect(wxPoint(r.left, r.top), wxPoint(r.right - 1, r.bottom - 1));
    }
    return wxRect();
#elif defined(__WXGTK__)
    if (menu == nullptr || menu->m_menu == nullptr)
        return wxRect();
    GtkWidget* topo = gtk_widget_get_toplevel(menu->m_menu);
    GdkWindow* gw   = topo != nullptr ? gtk_widget_get_window(topo) : nullptr;
    if (gw == nullptr || !gtk_widget_get_mapped(topo))
        return wxRect();
    GdkRectangle r;
    gdk_window_get_frame_extents(gw, &r);
    const wxRect ret(r.x, r.y, r.width, r.height);
    return ret.Contains(mouse) ? ret : wxRect();
#else
    (void) menu;
    (void) mouse;
    return wxRect(); // macOS: menus nativos, sem cartão por enquanto
#endif
}

wxTimer& relogio_menu()
{
    static wxTimer* t = [] {
        auto* r = new wxTimer();
        r->Bind(wxEVT_TIMER, [](wxTimerEvent&) {
            if (!ligada() || g_menu_chave.empty() || g_menu.IsEmpty() || !g_menu.Contains(wxGetMousePosition()))
                return;
            wxWindow* janela = wxTheApp != nullptr ? wxTheApp->GetTopWindow() : nullptr;
            if (janela == nullptr || !janela->IsShown())
                return;
            const wxRect      menu  = g_menu;
            const std::string chave = g_menu_chave;
            const bool        sub   = g_menu_sub;
            if (Cartao* velho = g_cartao.get())
                velho->Destroy();
            g_cartao       = new Cartao(janela, g_pedido.partes, g_pedido.img, g_pedido.extra);
            const wxSize t = g_cartao->GetSize();
            const wxPoint mouse = wxGetMousePosition();
            const wxRect a = area_da_tela(mouse);
            const int    folga = janela->FromDIP(4);
            int          x;
            if (sub) {
                // Item com submenu (Arquivo, Edição, Vista, Ajuda...): o submenu abre à direita, então o cartão fica à
                // esquerda do menu. Sem espaço à esquerda, não aparece (cobrir o submenu atrapalha mais do que ajuda).
                x = menu.GetLeft() - t.x - folga;
                if (x < a.GetLeft()) {
                    esconder();
                    return;
                }
            } else {
                x = menu.GetRight() + folga;
                if (x + t.x > a.GetRight())
                    x = menu.GetLeft() - t.x - folga;
                x = std::max(a.GetLeft(), x);
            }
            int y = std::min(mouse.y - janela->FromDIP(12), a.GetBottom() - t.y);
            y     = std::max(a.GetTop(), y);
            g_cartao->Position(wxPoint(x, y), wxSize(0, 0));
            g_cartao->Show();
            g_menu       = menu;
            g_menu_chave = chave;
            g_menu_sub   = sub;
            vigia_menu().Start(300);
        });
        return r;
    }();
    return *t;
}

// Enquanto o cartão de menu está aberto: some quando o mouse sai do menu (o menu pode ter fechado sem aviso).
wxTimer& vigia_menu()
{
    static wxTimer* t = [] {
        auto* r = new wxTimer();
        r->Bind(wxEVT_TIMER, [r](wxTimerEvent&) {
            if (g_cartao.get() == nullptr || g_menu.IsEmpty()) {
                r->Stop();
                return;
            }
            const wxPoint m = wxGetMousePosition();
            if (!g_menu.Contains(m) && !g_cartao->GetScreenRect().Contains(m)) {
                r->Stop();
                esconder();
            }
        });
        return r;
    }();
    return *t;
}

void ao_destacar(wxMenuEvent& e)
{
    e.Skip(); // a ajuda de sempre na barra de status continua
    if (!ligada())
        return;
    const int   id   = e.GetMenuId();
    wxMenu*     menu = e.GetMenu();
    wxMenuItem* item = (menu != nullptr && id != wxID_NONE && id != wxID_SEPARATOR) ? menu->FindItem(id) : nullptr;
    std::string chave;
    if (item != nullptr) {
        const auto mk = marcados().find(id);
        if (mk != marcados().end())
            chave = mk->second;
        else {
            const auto r = rotulos().find(normalizar(item->GetItemLabelText()));
            if (r != rotulos().end())
                chave = r->second;
        }
    }
    const auto it = chave.empty() ? partes_m().end() : partes_m().find(chave);
    if (it == partes_m().end()) {
        relogio_menu().Stop();
        if (!g_menu_chave.empty())
            esconder();
        return;
    }
    if (chave == g_menu_chave)
        return; // o mesmo item (o aviso passa pelo submenu e pelo menu de cima)
    const wxRect r = retangulo_do_menu(item->GetMenu() != nullptr ? item->GetMenu() : menu);
    relogio().Stop();
    esconder();
    g_alvo = nullptr;
    if (r.IsEmpty())
        return;
    const bool sub = item->IsSubMenu();
    if (sub && g_sub_aberto != nullptr && item->GetSubMenu() == g_sub_aberto)
        return; // o submenu deste item já está aberto: nada de cartão
    g_pedido     = {it->second, boost::filesystem::path(), wxString()};
    g_menu       = r;
    g_menu_chave = chave;
    g_menu_sub   = sub;
    relogio_menu().StartOnce(sub ? 1000 : 350); // com submenu: só depois de ~1 s parado
}

// Um submenu abriu: o cartão de item com submenu sai na hora (e não aparece depois, se ainda estava para abrir).
void ao_abrir_menu(wxMenuEvent& e)
{
    e.Skip();
    wxMenu* m = e.GetMenu();
    if (m == nullptr)
        return;
    if (m->GetParent() == nullptr) {
        g_sub_aberto = nullptr; // menu de cima abrindo de novo: nenhum submenu aberto ainda
        return;
    }
    g_sub_aberto = m;
    if (g_menu_sub) {
        relogio_menu().Stop();
        esconder();
    }
}

void ao_fechar_menu(wxMenuEvent& e)
{
    e.Skip();
    // Fechou o submenu aberto ou o menu de cima (que leva os submenus junto): nenhum submenu aberto.
    if (e.GetMenu() == nullptr || e.GetMenu() == g_sub_aberto || e.GetMenu()->GetParent() == nullptr)
        g_sub_aberto = nullptr;
    relogio_menu().Stop();
    if (!g_menu_chave.empty())
        esconder();
}

} // namespace

void ligar_cartao(wxWindow* campo, const std::string& opt_key)
{
    if (campo == nullptr || !ligada())
        return;
    const std::string chave = sem_indice(opt_key);
    if (!partes_m().count(chave) || !tem_imagem(imagem_de(chave)))
        return;
    sem_dica(campo);
    prender(campo, campo, chave);
}

bool ligada()
{
    AppConfig* cfg = wxGetApp().app_config;
    return cfg == nullptr || cfg->get("filuna_pref_interface_autoajuda") != "false";
}

void ligar(bool sim)
{
    if (AppConfig* cfg = wxGetApp().app_config)
        cfg->set("filuna_pref_interface_autoajuda", sim ? "true" : "false");
}

wxString cartao(const std::string& opt_key)
{
    if (!ligada())
        return wxString();
    // "nozzle_temperature#0" -> "nozzle_temperature"
    const std::string chave = opt_key.substr(0, opt_key.find('#'));
    const auto&       m     = cartoes();
    const auto        it    = m.find(chave);
    return it == m.end() ? wxString() : it->second;
}

std::string cartao_ferramenta(const std::string& chave)
{
    if (!ligada())
        return {};
    std::string k = chave;
    for (const char* fim : {".svg", "_dark"}) {
        const std::string f(fim);
        if (k.size() > f.size() && k.compare(k.size() - f.size(), f.size(), f) == 0)
            k.resize(k.size() - f.size());
    }
    const auto& m  = cartoes();
    const auto  it = m.find(k);
    return it == m.end() ? std::string() : std::string(it->second.ToUTF8().data());
}

wxString cartao_interface(const std::string& chave)
{
    if (!ligada() || chave.empty())
        return wxString();
    const auto& m  = cartoes();
    const auto  it = m.find(chave);
    return it == m.end() ? wxString() : it->second;
}

void ligar_dica(wxWindow* w, std::function<std::string()> chave)
{
    if (w == nullptr || !chave)
        return;
    prender_dica(w, w, std::make_shared<std::function<std::string()>>(std::move(chave)));
}

void ligar_dica(wxWindow* w, const std::string& chave)
{
    ligar_dica(w, std::function<std::string()>([chave] { return chave; }));
}

void ligar_dica_arvore(wxWindow* w, const std::string& chave)
{
    if (w == nullptr || chave.empty())
        return;
    prender_dica_arvore(w, w, std::make_shared<std::function<std::string()>>([chave] { return chave; }));
}

void mostrar_cartao(wxWindow* w, const std::string& chave)
{
    relogio().Stop();
    esconder();
    g_alvo = nullptr;
    if (w == nullptr || !ligada())
        return;
    const auto it = partes_m().find(chave);
    if (it == partes_m().end())
        return;
    g_pedido = {it->second, imagem_de(chave), wxString()};
    g_alvo   = w;
    relogio().StartOnce(450);
}

void esconder_cartao()
{
    relogio().Stop();
    relogio_menu().Stop();
    esconder();
    g_alvo = nullptr;
}

void ligar_menu(wxMenu* menu)
{
    if (menu == nullptr)
        return;
    menu->Bind(wxEVT_MENU_HIGHLIGHT, &ao_destacar);
    menu->Bind(wxEVT_MENU_CLOSE, &ao_fechar_menu);
    menu->Bind(wxEVT_MENU_OPEN, &ao_abrir_menu);
    // Os submenus (Arquivo, Edição, Vista, Ajuda...) também: o aviso de "submenu abriu" chega a eles, não ao menu de cima.
    // Se o aviso também passar pelo menu de cima, cada função faz a mesma coisa duas vezes, sem efeito a mais.
    for (wxMenuItem* item : menu->GetMenuItems())
        if (item != nullptr && item->IsSubMenu())
            ligar_menu(item->GetSubMenu());
}

void marcar_item(wxMenuItem* item, const std::string& chave)
{
    if (item != nullptr && !chave.empty())
        marcados()[item->GetId()] = chave;
}

namespace {
// Já há uma dica (BeginTooltip) neste quadro, como o tempo da camada na barra de camadas: o cartão não entra por cima.
bool ja_tem_dica_neste_quadro()
{
    ImGuiContext* g = ImGui::GetCurrentContext();
    if (g == nullptr)
        return false;
    char nome[24];
    ImFormatString(nome, IM_ARRAYSIZE(nome), "##Tooltip_%02d", g->TooltipOverrideCount);
    ImGuiWindow* dica = ImGui::FindWindowByName(nome);
    return dica != nullptr && dica->Active;
}
} // namespace

bool imgui_cartao(const std::string& chave, bool em_cima)
{
    // O mouse precisa ficar parado 0,45 s sobre o mesmo controle; sair dele (um quadro sem ele) começa a conta de novo.
    static std::string ultima;
    static double      desde  = 0.;
    static int         quadro = -10;
    if (!em_cima || !ligada())
        return false;
    const auto it = partes_m().find(chave);
    if (it == partes_m().end())
        return false;
    const double agora   = ImGui::GetTime();
    const int    este_q  = ImGui::GetFrameCount();
    if (chave != ultima && quadro == este_q)
        return false; // outro controle já ficou com o cartão neste quadro: sem isso os dois se revezam e nenhum aparece
    if (chave != ultima || quadro < este_q - 1) {
        ultima = chave;
        desde  = agora;
    }
    quadro = este_q;
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        desde = agora; // arrastando a barra ou clicando: sem cartão
        return false;
    }
    if (ja_tem_dica_neste_quadro())
        return false;
    ImGuiWrapper& imgui = *wxGetApp().imgui();
    if (agora - desde < 0.45) {
        imgui.set_requires_extra_frame(); // a cena só redesenha com o mouse parado se alguém pedir
        return false;
    }
    const float esc = static_cast<float>(wxGetApp().em_unit()) / 10.f;
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(1.f, 253.f / 255.f, 249.f / 255.f, 1.f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.62f, 0.60f, 0.57f, 1.f));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(60.f / 255.f, 55.f / 255.f, 50.f / 255.f, 1.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.f * esc, 12.f * esc));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 0.f);
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 300.f * esc);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(179.f / 255.f, 18.f / 255.f, 79.f / 255.f, 1.f));
    const bool negrito = imgui.push_bold_font();
    ImGui::TextUnformatted(it->second.titulo.c_str());
    if (negrito)
        imgui.pop_bold_font();
    ImGui::PopStyleColor(1);
    ImGui::Dummy(ImVec2(0.f, 4.f * esc));
    ImGui::TextUnformatted(it->second.oque.c_str());
    if (!it->second.efeito.empty()) {
        ImGui::Dummy(ImVec2(0.f, 4.f * esc));
        ImGui::TextUnformatted(it->second.efeito.c_str());
    }
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(3);
    return true;
}


bool imgui_cartao_rotulo(const std::string& prefixo, const std::string& rotulo, bool em_cima)
{
    if (!em_cima || !ligada())
        return false;
    // Rótulo já traduzido (no idioma do programa) -> chave "<prefixo><texto original>": o texto original sai das chaves.
    static std::map<std::string, std::map<std::string, std::string>> por_idioma_e_prefixo;
    std::map<std::string, std::string>& m = por_idioma_e_prefixo[Filuna::idioma() + "\n" + prefixo];
    if (m.empty()) {
        for (const auto& [chave, p] : partes_m()) {
            if (chave.rfind(prefixo, 0) != 0)
                continue;
            const std::string msgid = chave.substr(prefixo.size());
            m.emplace(normalizar(wxGetTranslation(wxString::FromUTF8(msgid))), chave);
            m.emplace(normalizar(wxString::FromUTF8(msgid)), chave);
        }
        m.emplace(std::string(1, '\0'), std::string()); // lido uma vez, mesmo sem nenhum cartão
    }
    const auto achou = m.find(normalizar(wxString::FromUTF8(rotulo)));
    return achou != m.end() && !achou->second.empty() && imgui_cartao(achou->second, true);
}

namespace {
// Texto do cartão de ferramenta/gizmo da área 3D (o que cartao_ferramenta devolve), sem o que vem depois.
std::string cartao_no_texto(const std::string& texto)
{
    for (const auto& [chave, t] : cartoes()) {
        if (chave.rfind("ferramenta:", 0) != 0 && chave.rfind("gizmo:", 0) != 0)
            continue;
        const std::string c(t.ToUTF8().data());
        if (texto.size() >= c.size() && texto.compare(0, c.size(), c) == 0 && (texto.size() == c.size() || texto[c.size()] == '\n'))
            return c;
    }
    return {};
}
} // namespace

bool imgui_e_cartao(const std::string& texto) { return ligada() && !texto.empty() && !cartao_no_texto(texto).empty(); }

void imgui_cores_do_cartao(bool empurrar)
{
    if (!empurrar) {
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(3);
        return;
    }
    const float esc = static_cast<float>(wxGetApp().em_unit()) / 10.f;
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(1.f, 253.f / 255.f, 249.f / 255.f, 1.f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.62f, 0.60f, 0.57f, 1.f));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(60.f / 255.f, 55.f / 255.f, 50.f / 255.f, 1.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.f * esc, 12.f * esc));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
}

void imgui_texto_do_cartao(const std::string& texto)
{
    const float         esc    = static_cast<float>(wxGetApp().em_unit()) / 10.f;
    ImGuiWrapper&       imgui  = *wxGetApp().imgui();
    const std::size_t   quebra = texto.find("\n\n");
    const std::string   titulo = texto.substr(0, quebra);
    const std::string   resto  = quebra == std::string::npos ? std::string() : texto.substr(quebra + 2);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 300.f * esc);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(179.f / 255.f, 18.f / 255.f, 79.f / 255.f, 1.f));
    const bool negrito = imgui.push_bold_font();
    ImGui::TextUnformatted(titulo.c_str());
    if (negrito)
        imgui.pop_bold_font();
    ImGui::PopStyleColor(1);
    if (!resto.empty()) {
        ImGui::Dummy(ImVec2(0.f, 4.f * esc));
        ImGui::TextUnformatted(resto.c_str());
    }
    ImGui::PopTextWrapPos();
}

}}} // namespace Slic3r::GUI::FilunaAutoajuda
