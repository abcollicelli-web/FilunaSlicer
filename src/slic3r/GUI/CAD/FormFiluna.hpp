#ifndef slic3r_GUI_FormFiluna_hpp_
#define slic3r_GUI_FormFiluna_hpp_

// Filuna CAD: the small form the Design's own windows are made of.

#include "slic3r/GUI/CAD/DesignPanel.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/GUI_Utils.hpp"
#include "slic3r/GUI/Widgets/Button.hpp"
#include "slic3r/GUI/Widgets/ComboBox.hpp"
#include "slic3r/GUI/Widgets/Label.hpp"
#include "slic3r/GUI/Widgets/TextInput.hpp"

#include <wx/display.h>
#include <wx/sizer.h>
#include <wx/statbmp.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <vector>

namespace Slic3r { namespace GUI {

inline wxString numero_curto(double v, int casas = 1) { return wxString::FromCDouble(v, casas); }

inline wxBitmap filuna_bitmap(const std::vector<uint8_t>& rgb, int w, int h)
{
    if (w <= 0 || h <= 0 || rgb.size() < size_t(w) * size_t(h) * 3) return wxNullBitmap;
    wxImage im(w, h, false);
    std::memcpy(im.GetData(), rgb.data(), size_t(w) * size_t(h) * 3);
    return wxBitmap(im);
}

// A small form in Orca's dialog style: labelled fields, a line of notes and the buttons at the bottom right.
class FormFiluna : public DPIDialog
{
public:
    FormFiluna(wxWindow* parent, const wxString& titulo)
        : DPIDialog(parent, wxID_ANY, titulo, wxDefaultPosition, wxDefaultSize, wxCAPTION | wxCLOSE_BOX)
    {
        SetFont(Label::Body_14);
        SetBackgroundColour(*wxWHITE);
        m_top  = new wxBoxSizer(wxVERTICAL);
        m_form = new wxFlexGridSizer(2, FromDIP(8), FromDIP(12));
        m_form->AddGrowableCol(1);
        m_top->Add(m_form, 0, wxEXPAND | wxALL, FromDIP(16));
    }

    ::TextInput* texto(const wxString& rotulo, const wxString& valor, const wxString& unidade = wxEmptyString, int largura = 220)
    {
        m_form->Add(new wxStaticText(this, wxID_ANY, rotulo), 0, wxALIGN_CENTER_VERTICAL);
        auto* t = new ::TextInput(this, valor, unidade, "", wxDefaultPosition, wxSize(FromDIP(largura), -1), wxTE_PROCESS_ENTER);
        m_form->Add(t, 1, wxEXPAND);
        m_textos.push_back(t);
        return t;
    }
    ::TextInput* numero(const wxString& rotulo, double valor, const wxString& unidade = "mm")
    {
        wxString v = wxString::FromCDouble(valor, 2);
        while (v.Contains(".") && (v.EndsWith("0") || v.EndsWith("."))) { const bool fim = v.EndsWith("."); v.RemoveLast(); if (fim) break; }
        return texto(rotulo, v, unidade);
    }
    ::ComboBox* escolha(const wxString& rotulo, const std::vector<wxString>& opcoes, int sel)
    {
        m_form->Add(new wxStaticText(this, wxID_ANY, rotulo), 0, wxALIGN_CENTER_VERTICAL);
        auto* c = new ::ComboBox(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(FromDIP(220), -1), 0, nullptr, wxCB_READONLY);
        for (const wxString& o : opcoes) c->Append(o);
        c->SetSelection(sel);
        m_form->Add(c, 1, wxEXPAND);
        return c;
    }
    wxStaticText* nota(const wxString& t)
    {
        auto* s = new wxStaticText(this, wxID_ANY, t);
        s->Wrap(FromDIP(420));
        m_top->Add(s, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(16));
        return s;
    }
    void mudar_nota(wxStaticText* s, const wxString& t)
    {
        s->SetLabel(t);
        s->Wrap(FromDIP(420));
        ajustar();
    }
    // The main button's action answers true to close the window.
    Button* botoes(const wxString& principal, const wxString& fechar, std::function<bool()> ao_confirmar)
    {
        auto* linha = new wxBoxSizer(wxHORIZONTAL);
        linha->AddStretchSpacer();
        auto* f = new Button(this, fechar);
        f->SetStyle(ButtonStyle::Regular, ButtonType::Choice);
        f->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { fechar_janela(wxID_CANCEL); });
        linha->Add(f, 0, wxRIGHT, FromDIP(10));
        auto* p = new Button(this, principal);
        p->SetStyle(ButtonStyle::Confirm, ButtonType::Choice);
        auto agir = [this, ao_confirmar](wxCommandEvent&) {
            if (m_ocupado || DesignPanel::documento_em_uso()) return;
            m_ocupado     = true;
            const bool ok = ao_confirmar();
            m_ocupado     = false;
            if (ok) fechar_janela(wxID_OK);
        };
        p->Bind(wxEVT_BUTTON, agir);
        for (::TextInput* t : m_textos) t->Bind(wxEVT_TEXT_ENTER, agir);
        linha->Add(p, 0);
        m_top->Add(linha, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(16));
        Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent& e) { if (m_ocupado) e.Veto(); else fechar_janela(wxID_CANCEL); });
        Bind(wxEVT_CHAR_HOOK, [this](wxKeyEvent& e) { if (e.GetKeyCode() == WXK_ESCAPE) fechar_janela(wxID_CANCEL); else e.Skip(); });
        return p;
    }
    void pronto()
    {
        SetSizerAndFit(m_top);
        CenterOnParent();
        wxGetApp().UpdateDlgDarkUI(this);
        if (!m_textos.empty()) m_textos.front()->GetTextCtrl()->SetFocus();
    }
    void ajustar()
    {
        if (GetSizer() == nullptr) return;
        m_top->Layout();
        m_top->SetSizeHints(this);
        // A result with its picture makes the window taller: keep the buttons on the screen.
        const int    d    = wxDisplay::GetFromWindow(this);
        const wxRect tela = wxDisplay(d == wxNOT_FOUND ? 0u : unsigned(d)).GetClientArea();
        const wxRect r    = GetRect();
        const int    y    = std::max(tela.GetTop(), std::min(r.y, tela.GetBottom() - r.height));
        if (y != r.y) Move(r.x, y);
    }
    wxBoxSizer* corpo() { return m_top; }

    // "2,5" and "2.5" both work. False (and the field focused) when it is not a number within the range.
    static bool ler(::TextInput* t, double& v, double min, double max)
    {
        wxString s = t->GetTextCtrl()->GetValue();
        s.Replace(",", ".");
        double x = 0;
        if (!s.Trim(true).Trim(false).ToCDouble(&x) || !std::isfinite(x) || x < min || x > max) { t->GetTextCtrl()->SetFocus(); return false; }
        v = x;
        return true;
    }

protected:
    void on_dpi_changed(const wxRect&) override
    {
        for (::TextInput* t : m_textos) t->Rescale();
        ajustar();
        Refresh();
    }

private:
    void fechar_janela(int codigo)
    {
        if (m_ocupado) return;
        EndModal(codigo);
    }
    wxBoxSizer*               m_top{nullptr};
    wxFlexGridSizer*          m_form{nullptr};
    std::vector<::TextInput*> m_textos;
    bool                      m_ocupado{false};
};

}} // namespace Slic3r::GUI

#endif // slic3r_GUI_FormFiluna_hpp_
