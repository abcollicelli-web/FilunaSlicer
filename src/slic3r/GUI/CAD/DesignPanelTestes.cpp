// Filuna CAD: the Design's windows for the drop test, the heat test, the balance and the assembly guide. What they show
// is computed in CadTestes.cpp, the same functions the customer's AI calls.

#include "slic3r/GUI/CAD/CadTestes.hpp"
#include "slic3r/GUI/CAD/DesignPanel.hpp"
#include "slic3r/GUI/CAD/FormFiluna.hpp"
#include "slic3r/GUI/CAD/McpControl.hpp"
#include "slic3r/GUI/FilunaIdioma.hpp"

#include "libslic3r/CAD/CadDocument.hpp"

#include <Standard_Failure.hxx>

#include <boost/nowide/fstream.hpp>

#include <wx/filedlg.h>

#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace Slic3r { namespace GUI {

namespace {

using json = nlohmann::json;

wxString pt(const char* s) { return Filuna::trw(s); }
wxString u8(const std::string& s) { return wxString::FromUTF8(s.c_str(), s.size()); }

const std::array<const char*, 6> kLados{{"base", "topo", "esquerda", "direita", "frente", "tras"}};
std::vector<wxString>            nomes_dos_lados() { return {pt("Base"), pt("Topo"), pt("Lado esquerdo"), pt("Lado direito"), pt("Frente"), pt("Trás")}; }

::ComboBox* escolha_de_material(FormFiluna& dlg)
{
    std::vector<wxString> nomes;
    int                   sel  = 0;
    const std::string     base = CadForca::material_de(filuna_material_do_preparar()).id;
    for (const CadForca::Material& m : CadForca::materiais()) {
        if (base == m.id) sel = int(nomes.size());
        nomes.push_back(u8(m.nome));
    }
    return dlg.escolha(pt("Material"), nomes, sel);
}
std::string material_escolhido(::ComboBox* c) { return CadForca::materiais()[size_t(std::clamp(c->GetSelection(), 0, int(CadForca::materiais().size()) - 1))].id; }

wxStaticBitmap* por_figura(FormFiluna& dlg)
{
    auto* f = new wxStaticBitmap(&dlg, wxID_ANY, wxNullBitmap);
    f->Hide();
    dlg.corpo()->Add(f, 0, wxALIGN_CENTER_HORIZONTAL | wxLEFT | wxRIGHT | wxBOTTOM, dlg.FromDIP(12));
    return f;
}
void mostrar_figura(wxStaticBitmap* f, const std::vector<uint8_t>& rgb, int w, int h)
{
    const wxBitmap b = filuna_bitmap(rgb, w, h);
    if (!b.IsOk()) { f->Hide(); return; }
    f->SetBitmap(b);
    f->Show();
}

template<class R, class Conta> R calcular(R r, std::string& erro, Conta conta)
{
    try {
        r = conta();
    } catch (const Standard_Failure& ex) {
        erro = ex.what();
    } catch (const std::exception& ex) {
        erro = ex.what();
    }
    return r;
}

} // namespace

// The body a test acts on: the picked one, or the only one. -1 = the reason is already on the status line.
int DesignPanel::filuna_corpo_do_teste()
{
    if (m_doc.bodies.empty()) {
        set_status(StatusKind::Info, pt("Crie ou abra um corpo primeiro"));
        return -1;
    }
    if (m_sel_solid_body >= 0 && m_sel_solid_body < int(m_doc.bodies.size())) return m_sel_solid_body;
    if (m_doc.bodies.size() == 1) return 0;
    set_status(StatusKind::Info, pt("Escolha antes o corpo que vai ser testado"));
    return -1;
}

void DesignPanel::filuna_teste_de_queda()
{
    const int corpo = filuna_corpo_do_teste();
    if (corpo < 0) return;
    FormFiluna      dlg(this, pt("Teste de queda"));
    ::TextInput*    altura   = dlg.numero(pt("Altura da queda"), 1, "m");
    ::ComboBox*     lado     = dlg.escolha(pt("Lado que bate no chão"), nomes_dos_lados(), 0);
    ::ComboBox*     material = escolha_de_material(dlg);
    wxStaticBitmap* figura   = por_figura(dlg);
    wxStaticText*   texto    = dlg.nota(pt("Mostra onde a peça sofre mais quando cai e de que altura ela aguenta."));
    dlg.nota(pt("Estimativa para comparar: peça maciça, caindo reta em chão duro. Cair de quina é pior."));
    dlg.botoes(pt("Calcular"), pt("Fechar"), [&] {
        double m = 0;
        if (!FormFiluna::ler(altura, m, 0.001, 100)) { dlg.mudar_nota(texto, pt("Confira o número marcado.")); return false; }
        CadForca::PedidoQueda p;
        p.altura_mm = m * 1000;
        p.bate_em   = kLados[size_t(std::clamp(lado->GetSelection(), 0, 5))];
        p.material  = material_escolhido(material);
        dlg.mudar_nota(texto, pt("Calculando… pode levar até um minuto."));
        dlg.Update();
        std::string           erro;
        const CadForca::Queda q = calcular(CadForca::Queda{}, erro, [&] { return filuna_testar_queda(this, corpo, p); });
        if (!q.r.ok) { figura->Hide(); dlg.mudar_nota(texto, pt((erro.empty() ? q.r.erro : erro).c_str())); return false; }
        int        w = 0, h = 0;
        const auto rgb = filuna_imagem_da_forca(q.r, dlg.FromDIP(320), w, h);
        mostrar_figura(figura, rgb, w, h);
        wxString t = q.r.veredito == "aguenta" ? pt("Aguenta com sobra.") : q.r.veredito == "no_limite" ? pt("Está no limite: reforce antes de usar.") : pt("Deve quebrar nessa queda.");
        t += "\n" + wxString::Format(pt("Bate no chão a %s m/s. Altura que aguenta com folga: %s m."), numero_curto(q.velocidade_m_s), numero_curto(q.altura_maxima_mm / 1000, 2));
        t += "\n" + pt("Vermelho = onde quebra primeiro; azul = folgado. O desenho exagera a deformação.");
        for (const std::string& a : q.r.avisos) t += "\n• " + pt(a.c_str());
        dlg.mudar_nota(texto, t);
        return false;
    });
    dlg.pronto();
    dlg.ShowModal();
}

void DesignPanel::filuna_teste_de_calor()
{
    const int corpo = filuna_corpo_do_teste();
    if (corpo < 0) return;
    const bool tem_face = m_sel_solid_face >= 0;
    const int  face     = m_sel_solid_face;
    FormFiluna dlg(this, pt("Teste de calor"));
    std::vector<wxString> onde = nomes_dos_lados();
    if (tem_face) onde.insert(onde.begin(), pt("Face escolhida"));
    ::ComboBox*     quente   = dlg.escolha(pt("Onde esquenta"), onde, 0);
    ::ComboBox*     modo     = dlg.escolha(pt("O que você sabe"), {pt("A temperatura (°C)"), pt("A potência (W)")}, 0);
    ::TextInput*    valor    = dlg.numero(pt("Valor"), 60, "");
    ::TextInput*    ar       = dlg.numero(pt("Temperatura do ar"), 25, wxString::FromUTF8("°C"));
    ::ComboBox*     vento    = dlg.escolha(pt("Ar em volta"), {pt("Parado"), pt("Com ventilador")}, 0);
    ::ComboBox*     material = escolha_de_material(dlg);
    wxStaticBitmap* figura   = por_figura(dlg);
    wxStaticText*   texto    = dlg.nota(pt("Mostra até quanto a peça esquenta perto de LED, motor, chip ou xícara, e se ela amolece."));
    dlg.nota(pt("Conta de peça maciça depois de horas ligada, com valores típicos do material. Não vale para fogo."));
    dlg.botoes(pt("Calcular"), pt("Fechar"), [&] {
        double v = 0, a = 0;
        if (!FormFiluna::ler(valor, v, 0.001, 10000) || !FormFiluna::ler(ar, a, -50, 200)) { dlg.mudar_nota(texto, pt("Confira o número marcado.")); return false; }
        CadForca::PedidoCalor p;
        const int s = quente->GetSelection();
        if (tem_face && s == 0) p.quente.faces = {face};
        else                    p.quente.lado = kLados[size_t(std::clamp(s - (tem_face ? 1 : 0), 0, 5))];
        (modo->GetSelection() == 1 ? p.potencia_w : p.quente_c) = v;
        p.ambiente_c = a;
        p.troca      = vento->GetSelection() == 1 ? 30 : 10;
        p.material   = material_escolhido(material);
        dlg.mudar_nota(texto, pt("Calculando… pode levar até um minuto."));
        dlg.Update();
        std::string           erro;
        const CadForca::Calor r = calcular(CadForca::Calor{}, erro, [&] { return filuna_testar_calor(this, corpo, p); });
        if (!r.ok) { figura->Hide(); dlg.mudar_nota(texto, pt((erro.empty() ? r.erro : erro).c_str())); return false; }
        int        w = 0, h = 0;
        const auto rgb = filuna_imagem_das_faixas(r.xyz, r.faixas, dlg.FromDIP(320), w, h);
        mostrar_figura(figura, rgb, w, h);
        wxString t = r.veredito == "aguenta" ? pt("Aguenta esse calor.") : r.veredito == "no_limite" ? pt("Está no limite: use um material mais resistente ou afaste o calor.") : pt("Vai amolecer nesse calor.");
        t += "\n" + wxString::Format(pt("Vai de %s a %s °C. Este material começa a amolecer em %s °C."), numero_curto(r.min_c, 0), numero_curto(r.max_c, 0), numero_curto(r.amolece_c, 0));
        if (r.potencia_maxima_w > 0) t += " " + wxString::Format(pt("Potência máxima com folga: %s W."), numero_curto(r.potencia_maxima_w, 2));
        t += "\n" + pt("Vermelho = mais quente; azul = mais frio.");
        for (const std::string& x : r.avisos) t += "\n• " + pt(x.c_str());
        dlg.mudar_nota(texto, t);
        return false;
    });
    dlg.pronto();
    dlg.ShowModal();
}

void DesignPanel::filuna_ver_equilibrio()
{
    if (m_doc.bodies.empty()) {
        set_status(StatusKind::Info, pt("Crie ou abra um corpo primeiro"));
        return;
    }
    const int     corpo = m_sel_solid_body >= 0 && m_sel_solid_body < int(m_doc.bodies.size()) ? m_sel_solid_body : -1;
    FormFiluna    dlg(this, pt("Equilíbrio"));
    ::TextInput*  peso     = dlg.numero(pt("Peso da peça (0 = maciça)"), 0, "g");
    ::TextInput*  carga    = dlg.numero(pt("Carga em cima dela"), 0, "kg");
    ::ComboBox*   material = escolha_de_material(dlg);
    wxStaticText* texto    = dlg.nota(corpo >= 0 ? pt("Diz se o corpo escolhido fica em pé e que empurrão derruba.") : pt("Diz se a montagem à vista fica em pé e que empurrão derruba."));
    dlg.botoes(pt("Calcular"), pt("Fechar"), [&] {
        double g = 0, kg = 0;
        if (!FormFiluna::ler(peso, g, 0, 1e6) || !FormFiluna::ler(carga, kg, 0, 10000)) { dlg.mudar_nota(texto, pt("Confira o número marcado.")); return false; }
        std::string                erro;
        const CadMundo::Equilibrio e = calcular(CadMundo::Equilibrio{}, erro, [&] { return filuna_equilibrio(this, corpo, material_escolhido(material), g, kg * 1000, nullptr); });
        if (!e.ok) { dlg.mudar_nota(texto, pt((erro.empty() ? e.erro : erro).c_str())); return false; }
        wxString t = !e.em_pe ? pt("Não fica em pé assim: tomba sozinha.") : e.inclina_graus < 10 ? pt("Fica em pé, mas tomba fácil: alargue a base ou abaixe o peso.") : pt("Fica em pé firme.");
        if (e.em_pe)
            t += "\n" + wxString::Format(pt("Inclina até %s° antes de tombar. Um empurrão de %s g no topo já derruba."), numero_curto(e.inclina_graus, 0), numero_curto(e.empurrao_n / 9.80665 * 1000, 0));
        t += "\n" + wxString::Format(pt("Peso considerado: %s g."), numero_curto(e.massa_g, 0));
        dlg.mudar_nota(texto, t);
        return false;
    });
    dlg.pronto();
    dlg.ShowModal();
}

void DesignPanel::filuna_ver_guia()
{
    if (m_doc.bodies.empty()) {
        set_status(StatusKind::Info, pt("Crie ou abra um corpo primeiro"));
        return;
    }
    const json g = filuna_guia(this);
    const int  n = int(g["passos"].size());
    if (n == 0) {
        set_status(StatusKind::Info, pt("Nenhum corpo à vista para montar"));
        return;
    }
    const std::string titulo = g.value("titulo", std::string());
    FormFiluna        dlg(this, titulo.empty() ? pt("Guia de montagem") : u8(titulo));
    wxString          lista;
    for (const json& c : g["compras"]) lista += (lista.empty() ? wxString() : wxString("\n")) + wxString::FromUTF8("• ") + u8(c.value("quantidade", std::string())) + " " + u8(c.value("item", std::string()));
    if (!lista.empty()) dlg.nota(pt("Comprar ou separar:") + "\n" + lista);
    wxStaticBitmap* figura = por_figura(dlg);
    wxStaticText*   texto  = dlg.nota(" ");
    auto*           linha  = new wxBoxSizer(wxHORIZONTAL);
    auto*           antes  = new Button(&dlg, pt("Anterior"));
    auto*           depois = new Button(&dlg, pt("Próximo"));
    for (Button* b : {antes, depois}) b->SetStyle(ButtonStyle::Regular, ButtonType::Choice);
    linha->Add(antes, 0, wxRIGHT, dlg.FromDIP(10));
    linha->Add(depois, 0);
    dlg.corpo()->Add(linha, 0, wxALIGN_CENTER_HORIZONTAL | wxLEFT | wxRIGHT | wxBOTTOM, dlg.FromDIP(16));
    int  passo = 0;
    auto ir    = [&](int k) {
        if (DesignPanel::documento_em_uso()) return;   // the AI is changing the part right now
        passo = std::clamp(k, 0, n - 1);
        const json& s = g["passos"][size_t(passo)];
        int         w = 0, h = 0;
        const auto  rgb = filuna_imagem_do_passo(this, g, passo, dlg.FromDIP(360), w, h);
        mostrar_figura(figura, rgb, w, h);
        wxString t = wxString::Format(pt("Passo %d de %d:"), passo + 1, n) + " " + u8(s.value("titulo", std::string())) + "\n" + u8(s.value("texto", std::string()));
        if (const std::string c = s.value("cuidado", std::string()); !c.empty()) t += "\n" + pt("Cuidado:") + " " + u8(c);
        antes->Enable(passo > 0);
        depois->Enable(passo + 1 < n);
        dlg.mudar_nota(texto, t);
    };
    antes->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) { ir(passo - 1); });
    depois->Bind(wxEVT_BUTTON, [&](wxCommandEvent&) { ir(passo + 1); });
    dlg.botoes(pt("Salvar guia"), pt("Fechar"), [&] {
        wxFileDialog fd(&dlg, pt("Salvar guia de montagem"), wxEmptyString, "guia-de-montagem.html", pt("Página para abrir e imprimir (*.html)|*.html"), wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
        if (fd.ShowModal() != wxID_OK) return false;
        boost::nowide::ofstream f(std::string(fd.GetPath().ToUTF8()), std::ios::binary);
        f << filuna_guia_html(this, g);
        f.close();
        set_status(f ? StatusKind::Ok : StatusKind::Error, f ? pt("Guia de montagem salvo") : pt("Não foi possível gravar o guia"));
        return bool(f);
    });
    ir(0);
    dlg.pronto();
    ir(0);   // again with the window's real size
    dlg.ShowModal();
}

}} // namespace Slic3r::GUI
