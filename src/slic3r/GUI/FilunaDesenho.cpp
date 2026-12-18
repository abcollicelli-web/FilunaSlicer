#include "FilunaDesenho.hpp"

#include <algorithm>
#include <memory>

#include <wx/dcbuffer.h>
#include <wx/dcmemory.h>
#include <wx/graphics.h>
#include <wx/panel.h>
#include <wx/utils.h>

namespace Slic3r { namespace GUI {

wxFont filuna_fonte(const wxWindow* win, int altura, bool forte)
{
#ifdef __WXMSW__
    wxFontInfo info(wxSize(0, win->FromDIP(altura)));
#else
    wxFontInfo info(altura * 0.75);
#endif
    info.FaceName("Segoe UI");
    info.Weight(forte ? wxFONTWEIGHT_SEMIBOLD : wxFONTWEIGHT_NORMAL);
    return wxFont(info);
}

// ---------------------------------------------------------------- botão desenhado
FilunaBotaoBarra::FilunaBotaoBarra(wxWindow* parent, Icone icone, const wxString& texto, const wxString& dica)
    : wxControl(), m_icone(icone), m_texto(texto)
{
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    Create(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE);
    SetFont(filuna_fonte(this, 14));
    SetCursor(wxCursor(wxCURSOR_HAND));
    if (!dica.empty())
        SetToolTip(dica);
    Bind(wxEVT_PAINT, [this](wxPaintEvent&) { pintar(); });
    Bind(wxEVT_ENTER_WINDOW, [this](wxMouseEvent& e) { m_sobre = true; Refresh(); e.Skip(); });
    Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent& e) { m_sobre = false; Refresh(); e.Skip(); });
    Bind(wxEVT_LEFT_UP, [this](wxMouseEvent&) {
        if (m_acao && GetClientRect().Contains(ScreenToClient(wxGetMousePosition())))
            m_acao();
    });
    InvalidateBestSize();
    SetMinSize(DoGetBestSize());
}

void FilunaBotaoBarra::medir()
{
    InvalidateBestSize();
    SetMinSize(DoGetBestSize());
    if (GetParent() != nullptr)
        GetParent()->Layout();
    Refresh();
}

void FilunaBotaoBarra::definir_texto(const wxString& texto)
{
    if (texto == m_texto)
        return;
    m_texto = texto;
    medir();
}

void FilunaBotaoBarra::definir_icone(Icone icone)
{
    if (icone == m_icone)
        return;
    m_icone = icone;
    medir();
}

void FilunaBotaoBarra::definir_ligado(bool ligado)
{
    if (ligado == m_ligado)
        return;
    m_ligado = ligado;
    Refresh();
}

void FilunaBotaoBarra::definir_selo(int numero)
{
    if (numero == m_selo)
        return;
    m_selo = numero;
    Refresh();
}

void FilunaBotaoBarra::definir_cores(const wxColour& fundo, const wxColour& borda, const wxColour& texto)
{
    m_fundo = fundo;
    m_borda = borda;
    m_cor   = texto;
    Refresh();
}

void FilunaBotaoBarra::definir_foto(const wxImage& foto)
{
    m_foto = foto;
    Refresh();
}

wxSize FilunaBotaoBarra::DoGetBestSize() const
{
    if (m_icone == Icone::Avatar)
        return wxSize(FromDIP(46), FromDIP(44));
    int w = 0, h = 0;
    if (!m_texto.empty())
        GetTextExtent(m_texto, &w, &h);
    int largura = FromDIP(40);
    if (m_icone == Icone::Conta)
        largura = FromDIP(38 + 8 + 8 + 16 + 4) + w;
    else if (m_icone == Icone::Conexao && !m_texto.empty())
        largura = FromDIP(14 + 18 + 8 + 14) + w;
    else if (!m_texto.empty())
        largura = std::max(largura, w + FromDIP(28));
    return wxSize(largura, FromDIP(m_icone == Icone::Conta ? 44 : 40));
}

void FilunaBotaoBarra::pintar()
{
    wxAutoBufferedPaintDC dc(this);
    dc.SetBackground(wxBrush(GetParent()->GetBackgroundColour()));
    dc.Clear();
    std::unique_ptr<wxGraphicsContext> g(wxGraphicsContext::Create(dc));
    if (!g)
        return;
    const wxSize s     = GetClientSize();
    const double k     = FromDIP(100) / 100.0; // escala da tela
    wxColour     fundo = m_fundo.IsOk() ? m_fundo : FilunaCor::barra();
    wxColour     borda = m_borda.IsOk() ? m_borda : FilunaCor::borda();
    wxColour     cor   = m_cor.IsOk() ? m_cor : FilunaCor::texto();
    if (m_icone == Icone::Lupa)
        fundo = FilunaCor::caixa();
    if (m_icone == Icone::Conexao) {
        const bool n = FilunaCor::noite();
        fundo = m_ligado ? (n ? wxColour(15, 46, 34) : wxColour(220, 252, 231)) : (n ? wxColour(59, 20, 20) : wxColour(254, 226, 226));
        borda = m_ligado ? (n ? wxColour(20, 83, 45) : wxColour(187, 247, 208)) : (n ? wxColour(127, 29, 29) : wxColour(254, 202, 202));
        cor   = m_ligado ? (n ? wxColour(74, 222, 128) : wxColour(21, 128, 61)) : (n ? wxColour(248, 113, 113) : wxColour(185, 28, 28));
    }
    if (m_sobre && m_icone != Icone::Conexao)
        fundo = FilunaCor::grupo();
    const bool sem_caixa = m_icone == Icone::Avatar || m_icone == Icone::Conta;
    if (!sem_caixa) {
        g->SetBrush(wxBrush(fundo));
        g->SetPen(wxPen(borda, 1));
        g->DrawRoundedRectangle(1, 1, s.x - 2.5, s.y - 2.5, 12 * k);
    }
    const double cx = s.x / 2.0, cy = s.y / 2.0;
    auto desenhar = [&](const std::string& nome, int altura, double x, double y) {
        const wxBitmap b = filuna_icone(this, nome, altura);
        if (b.IsOk())
            g->DrawBitmap(b, x, y, b.GetWidth(), b.GetHeight());
    };
    auto centro = [&](const std::string& nome) { desenhar(filuna_do_tema(nome), 20, cx - 10 * k, cy - 10 * k); };
    double tw = 0, th = 0;
    if (!m_texto.empty()) {
        g->SetFont(GetFont(), cor);
        g->GetTextExtent(m_texto, &tw, &th);
    }
    switch (m_icone) {
    case Icone::Lupa: centro("filuna_barra_busca"); break;
    case Icone::Sino: centro("filuna_barra_sino"); break;
    case Icone::Remoto: centro("filuna_barra_remoto"); break;
    case Icone::Servidor: centro("filuna_barra_servidor"); break;
    case Icone::Lua: centro("filuna_barra_lua"); break;
    case Icone::Engrenagem: centro("filuna_barra_ajustes"); break;
    case Icone::Avatar:
        // rosto da mascote oficial (pedido do dono, 09/12/2026); sem o arquivo, o desenho antigo
        if (const wxBitmap rosto = filuna_imagem(this, "filuna_barra_mascote", 38); rosto.IsOk())
            g->DrawBitmap(rosto, cx - rosto.GetWidth() / 2.0, cy - rosto.GetHeight() / 2.0, rosto.GetWidth(), rosto.GetHeight());
        else
            desenhar("filuna_barra_avatar", 38, cx - 19 * k, cy - 19 * k);
        g->SetBrush(*wxTRANSPARENT_BRUSH);
        g->SetPen(wxPen(FilunaCor::rosa(), std::max(1, FromDIP(2))));
        g->DrawEllipse(cx - 20 * k, cy - 20 * k, 40 * k, 40 * k);
        g->SetPen(wxPen(FilunaCor::barra(), std::max(1, FromDIP(2))));
        g->SetBrush(wxBrush(wxColour(34, 197, 94)));
        g->DrawEllipse(cx + 9 * k, cy + 8 * k, 12 * k, 12 * k);
        break;
    case Icone::Conexao:
        desenhar(filuna_do_tema(m_ligado ? "filuna_barra_wifi_ok" : "filuna_barra_wifi_off"), 18,
                 m_texto.empty() ? cx - 9 * k : 14 * k, cy - 9 * k);
        if (!m_texto.empty()) {
            g->SetFont(GetFont(), cor);
            g->DrawText(m_texto, 40 * k, cy - th / 2);
        }
        break;
    case Icone::Conta:
        if (m_foto.IsOk()) { // foto da conta Google, já redonda
            const int     l = int(38 * k);
            const wxImage f = m_foto.Scale(l, l, wxIMAGE_QUALITY_HIGH);
            g->DrawBitmap(wxBitmap(f), 0, cy - l / 2.0, l, l);
        } else { // sem foto: a inicial do nome num círculo
            g->SetPen(*wxTRANSPARENT_PEN);
            g->SetBrush(wxBrush(wxColour(74, 111, 216)));
            g->DrawEllipse(1, cy - 18 * k, 36 * k, 36 * k);
            const wxString ini = m_texto.Left(1).Upper();
            g->SetFont(filuna_fonte(this, 16), *wxWHITE);
            double iw = 0, ih = 0;
            g->GetTextExtent(ini, &iw, &ih);
            g->DrawText(ini, 1 + 18 * k - iw / 2, cy - ih / 2);
        }
        g->SetFont(GetFont(), cor);
        g->DrawText(m_texto, 46 * k, cy - th / 2);
        desenhar(filuna_do_tema("filuna_barra_seta"), 16, 46 * k + tw + 8 * k, cy - 8 * k);
        break;
    default: break;
    }
    if (m_icone == Icone::Nenhum && !m_texto.empty()) {
        g->SetFont(GetFont(), cor);
        g->DrawText(m_texto, cx - tw / 2, cy - th / 2);
    }
    if (m_selo > 0) {
        const wxString n = m_selo > 9 ? wxString("9+") : wxString::Format("%d", m_selo);
        g->SetPen(wxPen(FilunaCor::barra(), 1));
        g->SetBrush(wxBrush(FilunaCor::rosa()));
        const double d = 17 * k;
        g->DrawEllipse(s.x - d - 1, 1, d, d);
        g->SetFont(filuna_fonte(this, 11), *wxWHITE);
        double w = 0, h = 0;
        g->GetTextExtent(n, &w, &h);
        g->DrawText(n, s.x - 1 - d / 2 - w / 2, 1 + d / 2 - h / 2);
    }
}

namespace {
class Divisor : public wxPanel
{
public:
    explicit Divisor(wxWindow* parent) : wxPanel(parent)
    {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        SetMinSize(FromDIP(wxSize(1, 32)));
        Bind(wxEVT_PAINT, [this](wxPaintEvent&) {
            wxAutoBufferedPaintDC dc(this);
            dc.SetBackground(wxBrush(FilunaCor::borda()));
            dc.Clear();
        });
    }
};
} // namespace

wxWindow* filuna_divisor(wxWindow* parent) { return new Divisor(parent); }

wxBitmap filuna_marca_da_barra(wxWindow* win)
{
    const wxBitmap marca = filuna_imagem(win, "Filuna_brand_mark", 30); // a marca das camadas, a mesma do ícone do programa
    const wxString nome  = "Filuna";
    const wxFont   fonte = filuna_fonte(win, 22, true).Bold();
    wxMemoryDC     dc;
    wxBitmap       medida(1, 1);
    dc.SelectObject(medida);
    dc.SetFont(fonte);
    const wxSize t = dc.GetTextExtent(nome);
    dc.SelectObject(wxNullBitmap);
    const int lado = marca.IsOk() ? marca.GetWidth() : win->FromDIP(30);
    const int seta = win->FromDIP(10);
    const int w    = win->FromDIP(10 + 8 + 8 + 10) + lado + t.x + seta;
    const int h    = win->FromDIP(42);
    wxBitmap  bmp(w, h, 24);
    dc.SelectObject(bmp);
    dc.SetBackground(wxBrush(FilunaCor::barra()));
    dc.Clear();
    {
        std::unique_ptr<wxGraphicsContext> g(wxGraphicsContext::Create(dc));
        if (g) {
            const double k = win->FromDIP(100) / 100.0;
            g->SetPen(wxPen(FilunaCor::borda(), 1));
            g->SetBrush(wxBrush(FilunaCor::barra()));
            g->DrawRoundedRectangle(1, 1, w - 2.5, h - 2.5, 12 * k);
            double x = 10 * k;
            if (marca.IsOk())
                g->DrawBitmap(marca, x, (h - marca.GetHeight()) / 2.0, marca.GetWidth(), marca.GetHeight());
            x += lado + 8 * k;
            g->SetFont(fonte, FilunaCor::texto());
            g->DrawText(nome, x, (h - t.y) / 2.0);
            x += t.x + 8 * k;
            // a setinha é desenhada: nem toda fonte tem o sinal "▾"
            g->SetPen(*wxTRANSPARENT_PEN);
            g->SetBrush(wxBrush(FilunaCor::apagado()));
            wxGraphicsPath p = g->CreatePath();
            p.MoveToPoint(x, h / 2.0 - 2 * k);
            p.AddLineToPoint(x + seta, h / 2.0 - 2 * k);
            p.AddLineToPoint(x + seta / 2.0, h / 2.0 + 3 * k);
            p.CloseSubpath();
            g->FillPath(p);
        }
    }
    dc.SelectObject(wxNullBitmap);
    return bmp;
}

// ---------------------------------------------------------------- menu lateral
int filuna_menu_passo(const wxWindow* win, int altura, int itens)
{
    // 2.5.116 (pedido do dono): letra maior e espaço menor entre os itens, para todos caberem sem nada escondido.
    // O passo encolhe até 30 px antes de esconder o quadro do pé (que sai primeiro quando a tela é baixa).
    const int cabe = (altura - win->FromDIP(14 + 96)) / std::max(1, itens);
    return std::max(win->FromDIP(30), std::min(win->FromDIP(42), cabe));
}

int filuna_menu_item_em(const wxWindow* win, int y, int altura, int itens)
{
    const int topo = win->FromDIP(14);
    const int i    = (y - topo) / filuna_menu_passo(win, altura, itens);
    return y >= topo && i < itens ? i : -1;
}

void filuna_desenhar_menu(wxWindow* win, wxDC& dc, const wxSize& s, const std::vector<FilunaItemMenu>& itens, int escolhido, int sobre,
                          bool online, const wxString& titulo, const wxString& estado, const std::string& pais,
                          const wxString& moeda, bool sobre_regiao)
{
    const bool noite = FilunaCor::noite();
    dc.SetBackground(wxBrush(FilunaCor::barra()));
    dc.Clear();
    std::unique_ptr<wxGraphicsContext> g(wxGraphicsContext::CreateFromUnknownDC(dc));
    if (!g)
        return;
    const double k = win->FromDIP(100) / 100.0;
    const int    n = int(itens.size());
    const int    h = filuna_menu_passo(win, s.y, n);
    double       w = 0, a = 0;
    for (int i = 0; i < n; ++i) {
        const double y   = win->FromDIP(14) + double(i) * h;
        const double alt = h - 2 * k;
        wxColour     cor = FilunaCor::texto();
        if (i == escolhido || i == sobre) {
            g->SetPen(*wxTRANSPARENT_PEN);
            g->SetBrush(wxBrush(i == escolhido ? (noite ? wxColour(27, 36, 64) : wxColour(238, 240, 255)) : FilunaCor::grupo()));
            g->DrawRoundedRectangle(12 * k, y, s.x - 24 * k, alt, 12 * k);
            if (i == escolhido)
                cor = noite ? wxColour(199, 208, 255) : wxColour(67, 56, 202);
        }
        const wxBitmap icone = filuna_icone(win, filuna_do_tema("filuna_trilho_" + itens[i].icone), 24);
        if (icone.IsOk())
            g->DrawBitmap(icone, 26 * k, y + (alt - icone.GetHeight()) / 2.0, icone.GetWidth(), icone.GetHeight());
        g->SetFont(filuna_fonte(win, 18), cor);
        g->GetTextExtent(itens[i].nome, &w, &a);
        g->DrawText(itens[i].nome, 64 * k, y + (alt - a) / 2.0);
        if (itens[i].selo > 0) {
            const wxString t = itens[i].selo > 9 ? wxString("9+") : wxString::Format("%d", itens[i].selo);
            const double   d = 22 * k;
            g->SetPen(*wxTRANSPARENT_PEN);
            g->SetBrush(wxBrush(FilunaCor::rosa()));
            g->DrawEllipse(s.x - 26 * k - d, y + (alt - d) / 2.0, d, d);
            g->SetFont(filuna_fonte(win, 12).Bold(), *wxWHITE);
            g->GetTextExtent(t, &w, &a);
            g->DrawText(t, s.x - 26 * k - d / 2 - w / 2, y + (alt - a) / 2.0);
        }
    }
    // quadro do pé: estado da ligação com o site (Farm e sincronização)
    const double topo = s.y - 84 * k;
    if (topo >= win->FromDIP(14) + double(n) * h) {
        g->SetPen(wxPen(FilunaCor::borda(), 1));
        g->SetBrush(wxBrush(FilunaCor::caixa()));
        g->DrawRoundedRectangle(12 * k, topo, s.x - 24 * k, 70 * k, 14 * k);
        g->SetFont(filuna_fonte(win, 16).Bold(), FilunaCor::texto());
        g->DrawText(titulo, 26 * k, topo + 12 * k);
        g->SetPen(*wxTRANSPARENT_PEN);
        g->SetBrush(wxBrush(online ? wxColour(34, 197, 94) : wxColour(239, 68, 68)));
        g->DrawEllipse(26 * k, topo + 46 * k, 9 * k, 9 * k);
        g->SetFont(filuna_fonte(win, 13, false), FilunaCor::apagado());
        g->DrawText(estado, 43 * k, topo + 41 * k);
        // país e moeda escolhidos: bandeira + símbolo; o clique abre a mesma janela da primeira abertura
        const wxRect r = filuna_menu_regiao(win, s, n);
        if (!pais.empty() && !r.IsEmpty()) {
            g->SetPen(wxPen(sobre_regiao ? FilunaCor::rosa() : FilunaCor::borda(), 1));
            g->SetBrush(wxBrush(sobre_regiao ? FilunaCor::grupo() : FilunaCor::caixa()));
            g->DrawRoundedRectangle(r.x, r.y, r.width, r.height, r.height / 2.0);
            filuna_desenhar_bandeira(g.get(), r.x + 10 * k, r.y + (r.height - 14 * k) / 2.0, 21 * k, 14 * k, pais);
            g->SetFont(filuna_fonte(win, 13).Bold(), FilunaCor::texto());
            g->GetTextExtent(moeda, &w, &a);
            g->DrawText(moeda, r.x + 38 * k, r.y + (r.height - a) / 2.0);
        }
    }
    g->SetPen(wxPen(FilunaCor::borda(), 1));
    g->StrokeLine(s.x - 1, 0, s.x - 1, s.y);
}

wxRect filuna_menu_regiao(const wxWindow* win, const wxSize& s, int itens)
{
    const double k    = win->FromDIP(100) / 100.0;
    const double topo = s.y - 84 * k;
    if (topo < win->FromDIP(14) + double(itens) * filuna_menu_passo(win, s.y, itens))
        return wxRect();
    const int largura = int(92 * k), altura = int(28 * k);
    return wxRect(int(s.x - 24 * k) - largura, int(topo + 36 * k), largura, altura);
}

void filuna_desenhar_bandeira(wxGraphicsContext* g, double x, double y, double w, double h, const std::string& pais)
{
    auto cor  = [](unsigned v) { return wxColour((v >> 16) & 255, (v >> 8) & 255, v & 255); };
    auto ret  = [&](double rx, double ry, double rw, double rh, unsigned c) {
        g->SetPen(*wxTRANSPARENT_PEN);
        g->SetBrush(wxBrush(cor(c)));
        g->DrawRectangle(x + rx * w, y + ry * h, rw * w, rh * h);
    };
    auto horiz = [&](std::initializer_list<std::pair<double, unsigned>> faixas) { // (fração da altura, cor)
        double ry = 0;
        for (const auto& f : faixas) { ret(0, ry, 1, f.first, f.second); ry += f.first; }
    };
    // triângulo por três pontos (frações da largura e da altura) e círculo pelo centro e o diâmetro (fração da altura)
    auto tri = [&](double x1, double y1, double x2, double y2, double x3, double y3, unsigned c) {
        wxGraphicsPath t = g->CreatePath();
        t.MoveToPoint(x + x1 * w, y + y1 * h); t.AddLineToPoint(x + x2 * w, y + y2 * h); t.AddLineToPoint(x + x3 * w, y + y3 * h); t.CloseSubpath();
        g->SetBrush(wxBrush(cor(c))); g->FillPath(t);
    };
    auto bola = [&](double cx, double cy, double d, unsigned c) {
        g->SetPen(*wxTRANSPARENT_PEN); g->SetBrush(wxBrush(cor(c)));
        g->DrawEllipse(x + cx * w - d * h / 2, y + cy * h - d * h / 2, d * h, d * h);
    };
    auto vert = [&](unsigned a, unsigned b, unsigned c) { ret(0, 0, 1. / 3, 1, a); ret(1. / 3, 0, 1. / 3 + 0.01, 1, b); ret(2. / 3, 0, 1. / 3, 1, c); };
    g->PushState();
    g->Clip(x, y, w, h);
    if (pais == "BR") {
        ret(0, 0, 1, 1, 0x009C3B);
        wxGraphicsPath losango = g->CreatePath();
        losango.MoveToPoint(x + w * .5, y + h * .12); losango.AddLineToPoint(x + w * .92, y + h * .5);
        losango.AddLineToPoint(x + w * .5, y + h * .88); losango.AddLineToPoint(x + w * .08, y + h * .5); losango.CloseSubpath();
        g->SetBrush(wxBrush(cor(0xFFDF00))); g->FillPath(losango);
        g->SetBrush(wxBrush(cor(0x002776))); g->DrawEllipse(x + w * .5 - h * .21, y + h * .29, h * .42, h * .42);
    } else if (pais == "US") {
        for (int i = 0; i < 7; ++i) ret(0, i * 2 / 13., 1, 1 / 13., 0xB22234);
        for (int i = 0; i < 6; ++i) ret(0, (i * 2 + 1) / 13., 1, 1 / 13., 0xFFFFFF);
        ret(0, 0, .42, 7 / 13., 0x3C3B6E);
    } else if (pais == "PT") {
        ret(0, 0, .4, 1, 0x006600); ret(.4, 0, .6, 1, 0xFF0000);
        g->SetBrush(wxBrush(cor(0xFFCC00))); g->DrawEllipse(x + w * .4 - h * .2, y + h * .3, h * .4, h * .4);
    } else if (pais == "ES") horiz({{.25, 0xAA151B}, {.5, 0xF1BF00}, {.25, 0xAA151B}});
    else if (pais == "AR") {
        horiz({{1. / 3, 0x74ACDF}, {1. / 3, 0xFFFFFF}, {1. / 3, 0x74ACDF}});
        g->SetBrush(wxBrush(cor(0xF6B40E))); g->DrawEllipse(x + w * .5 - h * .1, y + h * .4, h * .2, h * .2);
    } else if (pais == "BO") horiz({{1. / 3, 0xD52B1E}, {1. / 3, 0xF9E300}, {1. / 3, 0x007934}});
    else if (pais == "CL") { horiz({{.5, 0xFFFFFF}, {.5, 0xD52B1E}}); ret(0, 0, 1. / 3, .5, 0x0039A6); }
    else if (pais == "CO" || pais == "EC") horiz({{.5, 0xFCD116}, {.25, 0x003893}, {.25, 0xCE1126}});
    else if (pais == "PY") horiz({{1. / 3, 0xD52B1E}, {1. / 3, 0xFFFFFF}, {1. / 3, 0x0038A8}});
    else if (pais == "PE") vert(0xD91023, 0xFFFFFF, 0xD91023);
    else if (pais == "UY") {
        for (int i = 0; i < 9; ++i) ret(0, i / 9., 1, 1 / 9., i % 2 ? 0x0038A8 : 0xFFFFFF);
        ret(0, 0, .4, 5 / 9., 0xFFFFFF);
        g->SetBrush(wxBrush(cor(0xFCD116))); g->DrawEllipse(x + w * .2 - h * .15, y + h * .13, h * .3, h * .3);
    } else if (pais == "VE") horiz({{1. / 3, 0xFFCC00}, {1. / 3, 0x00247D}, {1. / 3, 0xCF142B}});
    else if (pais == "CA") { ret(0, 0, .25, 1, 0xD52B1E); ret(.25, 0, .5, 1, 0xFFFFFF); ret(.75, 0, .25, 1, 0xD52B1E); ret(.42, .3, .16, .4, 0xD52B1E); }
    else if (pais == "AO") { horiz({{.5, 0xCC092F}, {.5, 0x000000}}); bola(.5, .5, .32, 0xFFCB00); }
    else if (pais == "MZ") { horiz({{.3, 0x007168}, {.05, 0xFFFFFF}, {.3, 0x000000}, {.05, 0xFFFFFF}, {.3, 0xFCE100}}); tri(0, 0, .45, .5, 0, 1, 0xD21034); }
    else if (pais == "CV") { ret(0, 0, 1, 1, 0x003893); ret(0, .55, 1, .06, 0xFFFFFF); ret(0, .61, 1, .06, 0xCF2027); ret(0, .67, 1, .06, 0xFFFFFF); }
    else if (pais == "GW") { horiz({{.5, 0xFCD116}, {.5, 0x009E49}}); ret(0, 0, 1. / 3, 1, 0xCE1126); bola(1. / 6, .5, .3, 0x000000); }
    else if (pais == "ST") { horiz({{.28, 0x12AD2B}, {.44, 0xFFCE00}, {.28, 0x12AD2B}}); tri(0, 0, .33, .5, 0, 1, 0xD21034); }
    else if (pais == "TL") { ret(0, 0, 1, 1, 0xDC241F); tri(0, 0, .5, .5, 0, 1, 0xFFC726); tri(0, 0, .33, .5, 0, 1, 0x000000); }
    else if (pais == "GQ") { horiz({{1. / 3, 0x3E9A00}, {1. / 3, 0xFFFFFF}, {1. / 3, 0xE32118}}); tri(0, 0, .2, .5, 0, 1, 0x0073CE); }
    else if (pais == "GY") { ret(0, 0, 1, 1, 0x009E49); tri(0, 0, 1, .5, 0, 1, 0xFCD116); tri(0, 0, .5, .5, 0, 1, 0xCE1126); }
    else if (pais == "SR") { horiz({{.2, 0x377E3F}, {.1, 0xFFFFFF}, {.4, 0xB40A2D}, {.1, 0xFFFFFF}, {.2, 0x377E3F}}); bola(.5, .5, .25, 0xECC81D); }
    else if (pais == "IT") vert(0x009246, 0xFFFFFF, 0xCE2B37);
    else if (pais == "FR") vert(0x0055A4, 0xFFFFFF, 0xEF4135);
    else if (pais == "IE") vert(0x169B62, 0xFFFFFF, 0xFF883E);
    else if (pais == "BE") vert(0x000000, 0xFDDA24, 0xEF3340);
    else if (pais == "DE") horiz({{1. / 3, 0x000000}, {1. / 3, 0xDD0000}, {1. / 3, 0xFFCE00}});
    else if (pais == "NL") horiz({{1. / 3, 0xAE1C28}, {1. / 3, 0xFFFFFF}, {1. / 3, 0x21468B}});
    else if (pais == "LU") horiz({{1. / 3, 0xEF3340}, {1. / 3, 0xFFFFFF}, {1. / 3, 0x00A3E0}});
    else if (pais == "AT") horiz({{1. / 3, 0xC8102E}, {1. / 3, 0xFFFFFF}, {1. / 3, 0xC8102E}});
    else ret(0, 0, 1, 1, 0xCCCCCC);
    g->PopState();
    g->SetPen(wxPen(wxColour(0, 0, 0, 40), 1));
    g->SetBrush(*wxTRANSPARENT_BRUSH);
    g->DrawRectangle(x, y, w, h);
}

// ---------------------------------------------------------------- faixa do botão do menu
int filuna_alca_largura(const wxWindow* win) { return win->FromDIP(56); }

wxRect filuna_alca_botao(const wxWindow* win) { return wxRect(win->FromDIP(8), win->FromDIP(14), win->FromDIP(40), win->FromDIP(40)); }

int filuna_alca_item_em(const wxWindow* win, int y, int altura, int itens)
{
    const int topo = win->FromDIP(14 + 40 + 12);
    const int passo = std::max(win->FromDIP(34), std::min(win->FromDIP(46), (altura - topo - win->FromDIP(10)) / std::max(1, itens)));
    const int i = (y - topo) / passo;
    return y >= topo && i < itens ? i : -1;
}

void filuna_desenhar_alca_icones(wxWindow* win, wxDC& dc, const wxSize& s, const std::vector<FilunaItemMenu>& itens, int escolhido, int sobre)
{
    std::unique_ptr<wxGraphicsContext> g(wxGraphicsContext::CreateFromUnknownDC(dc));
    if (!g)
        return;
    const double k     = win->FromDIP(100) / 100.0;
    const int    n     = int(itens.size());
    const int    topo  = win->FromDIP(14 + 40 + 12);
    const int    passo = std::max(win->FromDIP(34), std::min(win->FromDIP(46), (s.y - topo - win->FromDIP(10)) / std::max(1, n)));
    const bool   noite = FilunaCor::noite();
    for (int i = 0; i < n; ++i) {
        const double y = topo + double(i) * passo;
        if (i == escolhido || i == sobre) {
            g->SetPen(*wxTRANSPARENT_PEN);
            g->SetBrush(wxBrush(i == escolhido ? (noite ? wxColour(27, 36, 64) : wxColour(238, 240, 255)) : FilunaCor::grupo()));
            g->DrawRoundedRectangle(8 * k, y + 1 * k, s.x - 16 * k, passo - 2 * k, 10 * k);
        }
        const wxBitmap icone = filuna_icone(win, filuna_do_tema("filuna_trilho_" + itens[i].icone), 22);
        if (icone.IsOk())
            g->DrawBitmap(icone, (s.x - icone.GetWidth()) / 2.0, y + (passo - icone.GetHeight()) / 2.0, icone.GetWidth(), icone.GetHeight());
        if (itens[i].selo > 0) {
            g->SetPen(*wxTRANSPARENT_PEN);
            g->SetBrush(wxBrush(FilunaCor::rosa()));
            g->DrawEllipse(s.x / 2.0 + 7 * k, y + 6 * k, 9 * k, 9 * k);
        }
    }
}

void filuna_desenhar_alca(wxWindow* win, wxDC& dc, const wxSize& s, bool menu_aberto, bool sobre)
{
    dc.SetPen(*wxTRANSPARENT_PEN);
    dc.SetBrush(wxBrush(FilunaCor::barra()));
    dc.DrawRectangle(0, 0, s.x, s.y);
    std::unique_ptr<wxGraphicsContext> g(wxGraphicsContext::CreateFromUnknownDC(dc));
    if (!g)
        return;
    const double k = win->FromDIP(100) / 100.0;
    const wxRect b = filuna_alca_botao(win);
    g->SetPen(wxPen(FilunaCor::borda(), 1));
    g->SetBrush(wxBrush(sobre || menu_aberto ? FilunaCor::grupo() : FilunaCor::caixa()));
    g->DrawRoundedRectangle(b.x + 0.5, b.y + 0.5, b.width - 1, b.height - 1, 12 * k);
    const double cx = b.x + b.width / 2.0, cy = b.y + b.height / 2.0;
    g->SetPen(wxPen(FilunaCor::texto(), std::max(1, win->FromDIP(2))));
    if (menu_aberto) {
        // seta para a esquerda: esconder o menu
        wxGraphicsPath p = g->CreatePath();
        p.MoveToPoint(cx + 3 * k, cy - 6 * k);
        p.AddLineToPoint(cx - 3 * k, cy);
        p.AddLineToPoint(cx + 3 * k, cy + 6 * k);
        g->StrokePath(p);
    } else {
        // três linhas: mostrar o menu
        for (int i = -1; i <= 1; ++i)
            g->StrokeLine(cx - 8 * k, cy + i * 6 * k, cx + 8 * k, cy + i * 6 * k);
    }
    g->SetPen(wxPen(FilunaCor::borda(), 1));
    g->StrokeLine(s.x - 1, 0, s.x - 1, s.y);
}

}} // namespace Slic3r::GUI
