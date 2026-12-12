#include "FilunaAdmin.hpp"

#include "FilunaIdioma.hpp"
#include "FilunaManutencao.hpp"
#include "FilunaPanel.hpp"
#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "libslic3r/AppConfig.hpp"
#include "libslic3r/Semver.hpp"
#include "libslic3r/Utils.hpp"
#include "libslic3r/libslic3r.h"
#include "libslic3r/miniz_extension.hpp"
#include "slic3r/Utils/Http.hpp"

#include <wx/icon.h>
#include <wx/msgdlg.h>
#include <wx/stdpaths.h>
#include <wx/toplevel.h>
#include <wx/utils.h>

#include <boost/filesystem.hpp>
#include <boost/log/trivial.hpp>
#include <boost/nowide/convert.hpp>
#include <boost/nowide/fstream.hpp>

#include <atomic>
#include <chrono>
#include <ctime>
#include <functional>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <wincrypt.h>
#include "FilunaCorrecao.hpp"
#pragma comment(lib, "crypt32.lib")
#endif

namespace Slic3r { namespace GUI { namespace FilunaAdmin {

using nlohmann::json;
namespace fs = boost::filesystem;

namespace {

constexpr const char* API          = "/api/admin/v1";
constexpr int         PEDIDO_SEG   = 10 * 60;     // o pedido de entrada vale 10 minutos (o servidor também)
constexpr size_t      PACOTE_MAX   = 1500u * 1024u * 1024u;
constexpr const char* NOME_ADMIN   = "Filuna Slicer Admin";

struct Sessao
{
    std::string token, nome, email, conta;
    bool        dono = false;
};

struct Pedido
{
    int         id = 0, geracao = 0;
    std::string nonce, estado, erro;
    std::time_t criado = 0;
};

std::mutex        g_trava;
Sessao            g_sessao;
bool              g_sessao_lida = false;
Pedido            g_pedido;
json              g_versao = json{{"estado", "nao_verificada"}};
std::atomic<bool> g_ocupado{false};

std::string token_do_slicer()
{
    AppConfig* cfg = wxGetApp().app_config;
    return cfg != nullptr ? cfg->get("filuna_token") : std::string();
}

std::string marca_da_conta(const std::string& token) { return token.empty() ? std::string() : std::to_string(std::hash<std::string>{}(token)); }

fs::path pasta_admin() { return fs::path(data_dir()) / "filuna" / "admin"; }

fs::path pasta_do_programa() { return fs::path(wxStandardPaths::Get().GetExecutablePath().ToUTF8().data()).parent_path(); }

std::string nome_do_exe() { return fs::path(wxStandardPaths::Get().GetExecutablePath().ToUTF8().data()).filename().string(); }

// ---------- sessão guardada com a proteção de dados do Windows (só esta conta do Windows abre) ----------
#ifdef _WIN32
void gravar_sessao(const Sessao& s)
{
    boost::system::error_code ec;
    fs::create_directories(pasta_admin(), ec);
    const fs::path arq = pasta_admin() / "sessao.bin";
    if (s.token.empty()) {
        fs::remove(arq, ec);
        return;
    }
    const std::string texto = json{{"token", s.token}, {"nome", s.nome}, {"email", s.email}, {"conta", s.conta}, {"dono", s.dono}}.dump();
    DATA_BLOB entrada{static_cast<DWORD>(texto.size()), reinterpret_cast<BYTE*>(const_cast<char*>(texto.data()))}, saida{0, nullptr};
    if (!CryptProtectData(&entrada, L"Filuna Slicer Admin", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &saida))
        return;
    boost::nowide::ofstream o(arq.string(), std::ios::binary | std::ios::trunc);
    o.write(reinterpret_cast<const char*>(saida.pbData), static_cast<std::streamsize>(saida.cbData));
    LocalFree(saida.pbData);
}

Sessao ler_sessao()
{
    Sessao                  s;
    boost::nowide::ifstream i((pasta_admin() / "sessao.bin").string(), std::ios::binary);
    if (!i)
        return s;
    std::string dados((std::istreambuf_iterator<char>(i)), std::istreambuf_iterator<char>());
    if (dados.empty() || dados.size() > 64 * 1024)
        return s;
    DATA_BLOB entrada{static_cast<DWORD>(dados.size()), reinterpret_cast<BYTE*>(dados.data())}, saida{0, nullptr};
    if (!CryptUnprotectData(&entrada, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &saida))
        return s;
    const json j = json::parse(std::string(reinterpret_cast<const char*>(saida.pbData), saida.cbData), nullptr, false);
    SecureZeroMemory(saida.pbData, saida.cbData);
    LocalFree(saida.pbData);
    if (j.is_object()) {
        s.token = j.value("token", std::string());
        s.nome  = j.value("nome", std::string());
        s.email = j.value("email", std::string());
        s.conta = j.value("conta", std::string());
        s.dono  = j.value("dono", false);
    }
    return s;
}
#else
void   gravar_sessao(const Sessao&) {}
Sessao ler_sessao() { return Sessao(); }
#endif

// Sessão da conta que está no Slicer agora (outra conta, ou sem conta = modo desligado).
Sessao sessao_atual()
{
    std::lock_guard<std::mutex> g(g_trava);
    if (!g_sessao_lida) {
        g_sessao      = ler_sessao();
        g_sessao_lida = true;
    }
    const std::string conta = marca_da_conta(token_do_slicer());
    return (!conta.empty() && g_sessao.conta == conta) ? g_sessao : Sessao();
}

void trocar_sessao(const Sessao& s)
{
    {
        std::lock_guard<std::mutex> g(g_trava);
        g_sessao      = s;
        g_sessao_lida = true;
    }
    gravar_sessao(s);
}

void avisar(const std::string& evento, const json& dados)
{
    wxGetApp().CallAfter([evento, dados] { FilunaPanel::broadcast(evento, dados); });
}

// ---------- rede ----------
struct Resposta
{
    unsigned    status = 0;
    json        corpo;
    std::string erro;
};

Resposta chamar(const std::string& metodo, const std::string& caminho, const std::string& token, const json& corpo = json(),
                const std::string& pedido_nonce = std::string())
{
    Resposta          r;
    const std::string url  = filuna_site_base() + API + caminho;
    Http              http = metodo == "POST" ? Http::post(url) : Http::get(url);
    http.tls_verify(true);
    http.timeout_connect(10);
    http.timeout_max(60);
    http.header("Authorization", "Bearer " + token);
    if (!pedido_nonce.empty())
        http.header("X-Filuna-Pedido", pedido_nonce);
    if (metodo == "POST")
        http.header("Content-Type", "application/json").set_post_body(corpo.is_null() ? std::string("{}") : corpo.dump());
    http.on_complete([&](std::string b, unsigned st) { r.status = st, r.corpo = json::parse(b, nullptr, false); })
        .on_error([&](std::string b, std::string e, unsigned st) {
            r.status = st, r.erro = e;
            r.corpo  = json::parse(b, nullptr, false);
        })
        .perform_sync();
    if (r.corpo.is_object() && r.corpo.contains("erro") && r.corpo["erro"].is_string())
        r.erro = r.corpo["erro"].get<std::string>();
    else if (r.status == 0)
        r.erro = Filuna::tr("Sem conexão com o servidor Filuna.");
    else if (r.status >= 400 && r.erro.empty())
        r.erro = Filuna::tr("O servidor Filuna recusou o pedido.");
    return r;
}

json estado()
{
    const Sessao s = sessao_atual();
    json         p = nullptr;
    {
        std::lock_guard<std::mutex> g(g_trava);
        if (g_pedido.id > 0 || !g_pedido.estado.empty())
            p = {{"estado", g_pedido.estado}, {"erro", g_pedido.erro},
                 {"segundos", std::max<long>(0, PEDIDO_SEG - long(std::time(nullptr) - g_pedido.criado))}};
    }
    boost::system::error_code ec;
    const fs::path            anterior = fs::path(pasta_do_programa().string() + ".anterior");
    json                      v;
    {
        std::lock_guard<std::mutex> g(g_trava);
        v = g_versao;
    }
    std::string versao = FilunaManutencao::versao_para_mostrar();
    return {{"instalacao", true},
            {"ligado", !s.token.empty()},
            {"nome", s.nome},
            {"email", s.email},
            {"dono", s.dono},
            {"conta_no_slicer", !token_do_slicer().empty()},
            {"pedido", p},
            {"programa", NOME_ADMIN},
            {"versao", versao.empty() ? std::string(SLIC3R_VERSION) : versao},
            {"build", FilunaManutencao::build_local()},
            {"anterior", fs::is_directory(anterior, ec)},
            {"atualizacao", v}};
}

void avisar_estado() { avisar("admin.estado", estado()); }

// Aprovado: guarda o token do app admin para esta conta do Slicer.
void entrou(const json& r, const std::string& token_slicer)
{
    Sessao s;
    s.token = r.value("token", std::string());
    s.nome  = r.value("nome", std::string());
    s.email = r.value("email", std::string());
    s.dono  = r.value("dono", false);
    s.conta = marca_da_conta(token_slicer);
    trocar_sessao(s);
    {
        std::lock_guard<std::mutex> g(g_trava);
        g_pedido = Pedido();
    }
    BOOST_LOG_TRIVIAL(info) << "Filuna Admin: modo administrador ligado para " << s.email;
}

// Espera a decisão no app (o servidor é quem confere): a cada 3 s, até 10 minutos.
void vigiar_pedido(int geracao, int pid, std::string nonce, std::string token_slicer)
{
    std::thread([geracao, pid, nonce, token_slicer] {
        const auto fim = std::chrono::steady_clock::now() + std::chrono::seconds(PEDIDO_SEG + 15);
        while (std::chrono::steady_clock::now() < fim) {
            std::this_thread::sleep_for(std::chrono::seconds(3));
            {
                std::lock_guard<std::mutex> g(g_trava);
                if (g_pedido.geracao != geracao || g_pedido.id != pid)
                    return; // cancelado, trocado por outro pedido ou já resolvido pelo código
            }
            const Resposta r = chamar("GET", "/slicer/entrar/" + std::to_string(pid), token_slicer, json(), nonce);
            if (r.status == 200 && r.corpo.is_object()) {
                const std::string e = r.corpo.value("estado", std::string());
                if (e == "aprovado" && r.corpo.contains("token")) {
                    entrou(r.corpo, token_slicer);
                    return avisar_estado();
                }
                if (e == "recusado" || e == "usado") {
                    {
                        std::lock_guard<std::mutex> g(g_trava);
                        if (g_pedido.geracao == geracao)
                            g_pedido.id = 0, g_pedido.estado = e,
                            g_pedido.erro = Filuna::tr(e == "recusado" ? "A entrada foi recusada no app Filuna Admin." :
                                                                         "Esse pedido já foi usado. Peça de novo.");
                    }
                    return avisar_estado();
                }
            } else if (r.status == 404 || r.status == 403 || r.status == 401) {
                {
                    std::lock_guard<std::mutex> g(g_trava);
                    if (g_pedido.geracao == geracao)
                        g_pedido.id = 0, g_pedido.estado = "vencido", g_pedido.erro = r.erro;
                }
                return avisar_estado();
            }
        }
        {
            std::lock_guard<std::mutex> g(g_trava);
            if (g_pedido.geracao == geracao && g_pedido.id == pid)
                g_pedido.id = 0, g_pedido.estado = "vencido", g_pedido.erro = Filuna::tr("O pedido venceu. Peça de novo.");
        }
        avisar_estado();
    }).detach();
}

// ---------- atualização direta (só o administrador) ----------
// Documento (texto exato que foi assinado, ECDSA P-256 sobre o SHA-256, assinatura R||S em hexadecimal):
//   filuna-admin-versao-1
//   versao=2.5.108
//   build=<compilação>
//   zip_sha256=<64 dígitos>
//   tamanho=<bytes>
struct DocVersao
{
    std::string versao, build, zip_sha256;
    size_t      tamanho = 0;
};

bool so(const std::string& s, const char* permitidos) { return !s.empty() && s.find_first_not_of(permitidos) == std::string::npos; }

bool ler_doc(const std::string& texto, DocVersao& d)
{
    if (texto.size() > 4096)
        return false;
    std::istringstream in(texto);
    std::string        l;
    if (!std::getline(in, l) || l != "filuna-admin-versao-1")
        return false;
    while (std::getline(in, l)) {
        const size_t igual = l.find('=');
        if (igual == std::string::npos)
            return false;
        const std::string k = l.substr(0, igual), v = l.substr(igual + 1);
        if (k == "versao")
            d.versao = v;
        else if (k == "build")
            d.build = v;
        else if (k == "zip_sha256")
            d.zip_sha256 = v;
        else if (k == "tamanho") {
            if (!so(v, "0123456789") || v.size() > 12)
                return false;
            d.tamanho = size_t(std::stoull(v));
        } else
            return false;
    }
    return so(d.versao, "0123456789.") && Semver::parse(d.versao) && d.versao.size() <= 20 &&
           so(d.build, "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ._-") && d.build.size() <= 40 &&
           d.zip_sha256.size() == 64 && so(d.zip_sha256, "0123456789abcdef") && d.tamanho > 0 && d.tamanho <= PACOTE_MAX;
}

void definir_versao(const json& v)
{
    {
        std::lock_guard<std::mutex> g(g_trava);
        g_versao = v;
    }
    avisar_estado();
}

#ifdef _WIN32
// Roteiro que troca as pastas depois que este programa fecha. modo "trocar": a pasta .nova vira a do programa e a de
// agora vira .anterior. modo "voltar": a .anterior volta a ser a do programa e a de agora vira .anterior.
bool lancar_troca(const std::string& modo, std::string& erro)
{
    const fs::path   prog = pasta_do_programa(), pai = prog.parent_path();
    const std::wstring P = prog.wstring(), A = P + L".anterior", N = P + L".nova", T = P + L".troca";
    const std::wstring exe = (prog / fs::path(nome_do_exe())).wstring();
    const std::wstring falhou = (pasta_admin() / "troca-falhou.txt").wstring();
    const DWORD        pid    = GetCurrentProcessId();
    auto               u      = [](const std::wstring& w) { return boost::nowide::narrow(w); };
    std::ostringstream s;
    s << "@echo off\r\nchcp 65001 >nul\r\nset /a N=0\r\n:espera\r\n"
      << "tasklist /FI \"PID eq " << pid << "\" 2>nul | find \"" << pid << "\" >nul\r\n"
      << "if not errorlevel 1 (\r\n  set /a N+=1\r\n  if %N% GEQ 600 goto desistiu\r\n  ping -n 2 127.0.0.1 >nul\r\n  goto espera\r\n)\r\n"
      << "ping -n 3 127.0.0.1 >nul\r\n";
    if (modo == "trocar") {
        s << "if exist \"" << u(A) << "\" rmdir /s /q \"" << u(A) << "\"\r\n"
          << "move \"" << u(P) << "\" \"" << u(A) << "\" >nul\r\nif errorlevel 1 goto falhou\r\n"
          << "move \"" << u(N) << "\" \"" << u(P) << "\" >nul\r\nif errorlevel 1 (\r\n  move \"" << u(A) << "\" \"" << u(P)
          << "\" >nul\r\n  goto falhou\r\n)\r\n";
    } else {
        s << "move \"" << u(P) << "\" \"" << u(T) << "\" >nul\r\nif errorlevel 1 goto falhou\r\n"
          << "move \"" << u(A) << "\" \"" << u(P) << "\" >nul\r\nif errorlevel 1 (\r\n  move \"" << u(T) << "\" \"" << u(P)
          << "\" >nul\r\n  goto falhou\r\n)\r\n"
          << "move \"" << u(T) << "\" \"" << u(A) << "\" >nul\r\n";
    }
    s << "start \"\" \"" << u(exe) << "\"\r\nexit /b 0\r\n"
      << ":falhou\r\necho " << modo << " >\"" << u(falhou) << "\"\r\nstart \"\" \"" << u(exe) << "\"\r\nexit /b 1\r\n"
      << ":desistiu\r\necho espera >\"" << u(falhou) << "\"\r\nexit /b 2\r\n";

    // Para o caso da versão nova não abrir: um roteiro ao lado das pastas que volta para a anterior com dois cliques.
    std::ostringstream v;
    v << "@echo off\r\nchcp 65001 >nul\r\necho Volta o Filuna Slicer Admin para a versao anterior.\r\n"
      << "echo Feche o Filuna Slicer Admin antes de continuar.\r\npause\r\n"
      << "if not exist \"" << u(A) << "\" (\r\n  echo Nao ha versao anterior guardada.\r\n  pause\r\n  exit /b 1\r\n)\r\n"
      << "move \"" << u(P) << "\" \"" << u(T) << "\" >nul\r\nif errorlevel 1 (\r\n  echo O programa ainda esta aberto. Feche e tente de novo.\r\n  pause\r\n  exit /b 1\r\n)\r\n"
      << "move \"" << u(A) << "\" \"" << u(P) << "\" >nul\r\nif errorlevel 1 (\r\n  move \"" << u(T) << "\" \"" << u(P)
      << "\" >nul\r\n  echo Nao deu para trocar as pastas.\r\n  pause\r\n  exit /b 1\r\n)\r\n"
      << "move \"" << u(T) << "\" \"" << u(A) << "\" >nul\r\necho Pronto.\r\nstart \"\" \"" << u(exe) << "\"\r\n";

    boost::system::error_code ec;
    fs::create_directories(pasta_admin(), ec);
    fs::remove(pasta_admin() / "troca-falhou.txt", ec);
    const fs::path script = pasta_admin() / "trocar.cmd";
    {
        boost::nowide::ofstream o(script.string(), std::ios::binary | std::ios::trunc);
        o << s.str();
        if (!o.good()) {
            erro = Filuna::tr("Não deu para preparar a troca de versão.");
            return false;
        }
    }
    {
        boost::nowide::ofstream o((pai / "Voltar o Filuna Slicer Admin para a versao anterior.cmd").string(), std::ios::binary | std::ios::trunc);
        o << v.str();
    }
    const std::wstring param = L"/c \"\"" + script.wstring() + L"\"\"";
    // pasta de trabalho fora da pasta do programa: senão o próprio cmd.exe a prende e a troca não acontece
    const std::wstring onde  = pasta_admin().wstring();
    const HINSTANCE    h     = ShellExecuteW(nullptr, L"open", L"cmd.exe", param.c_str(), onde.c_str(), SW_HIDE);
    if (reinterpret_cast<INT_PTR>(h) <= 32) {
        erro = Filuna::tr("O Windows não deixou começar a troca de versão.");
        return false;
    }
    return true;
}

bool pasta_gravavel(const fs::path& p)
{
    const fs::path            teste = p / ".filuna-teste-gravar";
    boost::system::error_code ec;
    {
        boost::nowide::ofstream o(teste.string(), std::ios::binary | std::ios::trunc);
        if (!o)
            return false;
        o << "1";
    }
    fs::remove(teste, ec);
    return true;
}

void verificar_versao(std::string token)
{
    std::thread([token] {
        const Resposta r = chamar("GET", "/slicer/versao", token);
        if (r.status == 401) {
            trocar_sessao(Sessao());
            return definir_versao({{"estado", "erro"}, {"erro", Filuna::tr("Entre de novo no modo Admin.")}});
        }
        if (r.status == 404)
            return definir_versao({{"estado", "nenhuma"}});
        if (r.status != 200 || !r.corpo.is_object())
            return definir_versao({{"estado", "erro"}, {"erro", r.erro}});
        const std::string texto = r.corpo.value("documento", std::string()), assinatura = r.corpo.value("assinatura", std::string());
        DocVersao         d;
        // Arquivo sem assinatura válida nunca é aplicado: a conferência vem antes de qualquer outra coisa.
        if (!filuna_correcao::assinatura_confere(texto, assinatura) || !ler_doc(texto, d)) {
            BOOST_LOG_TRIVIAL(warning) << "Filuna Admin: versão do servidor com assinatura inválida, ignorada";
            return definir_versao({{"estado", "erro"}, {"erro", Filuna::tr("A versão do servidor não tem assinatura válida. Nada foi baixado.")}});
        }
        const std::string build_local = FilunaManutencao::build_local();
        std::string       atual       = FilunaManutencao::versao_para_mostrar();
        if (atual.empty())
            atual = SLIC3R_VERSION;
        json v = {{"versao", d.versao}, {"build", d.build}, {"tamanho", d.tamanho}, {"documento", texto}, {"assinatura", assinatura}};
        if (d.build == build_local)
            v["estado"] = "atual";
        else if (const auto a = Semver::parse(atual), n = Semver::parse(d.versao); a && n && *n < *a)
            v["estado"] = "antiga"; // nunca voltar versão por aqui: só pelo botão de voltar à anterior
        else
            v["estado"] = "disponivel";
        definir_versao(v);
    }).detach();
}

void baixar_versao(std::string token, json v)
{
    std::thread([token, v] {
        auto falha = [](const std::string& e) {
            g_ocupado = false;
            definir_versao({{"estado", "erro"}, {"erro", e}});
        };
        DocVersao d;
        if (!filuna_correcao::assinatura_confere(v.value("documento", std::string()), v.value("assinatura", std::string())) ||
            !ler_doc(v.value("documento", std::string()), d))
            return falha(Filuna::tr("A versão do servidor não tem assinatura válida. Nada foi baixado."));
        const fs::path prog = pasta_do_programa(), nova = fs::path(prog.string() + ".nova"), tmp = fs::path(prog.string() + ".nova-tmp");
        if (!pasta_gravavel(prog.parent_path()))
            return falha(Filuna::tr("A pasta onde está o Filuna Slicer Admin não aceita gravação. Mova a pasta dele para uma pasta sua (por exemplo, Documentos)."));
        boost::system::error_code ec;
        fs::create_directories(pasta_admin(), ec);
        const fs::path zip = pasta_admin() / (d.build + ".zip");
        std::string    corpo, erro;
        unsigned       status = 0;
        int            ultimo = -1;
        Http           http   = Http::get(filuna_site_base() + API + "/slicer/versao/arquivo");
        http.tls_verify(true);
        http.timeout_connect(15);
        http.timeout_max(3600);
        http.size_limit(d.tamanho + 1024);
        http.header("Authorization", "Bearer " + token)
            .on_progress([&](Http::Progress p, bool&) {
                const int pct = d.tamanho > 0 ? int(std::min<size_t>(100, p.dlnow * 100 / d.tamanho)) : 0;
                if (pct != ultimo) {
                    ultimo = pct;
                    avisar("admin.progresso", {{"feito", pct}});
                }
            })
            .on_complete([&](std::string b, unsigned st) { corpo = std::move(b), status = st; })
            .on_error([&](std::string, std::string e, unsigned st) { status = st, erro = e; })
            .perform_sync();
        if (status != 200)
            return falha(Filuna::tr("O servidor não entregou a versão nova.") + (erro.empty() ? std::string() : " (" + erro + ")"));
        if (corpo.size() != d.tamanho)
            return falha(Filuna::tr("A versão nova chegou com tamanho diferente do assinado. Nada foi trocado."));
        {
            boost::nowide::ofstream o(zip.string(), std::ios::binary | std::ios::trunc);
            o.write(corpo.data(), static_cast<std::streamsize>(corpo.size()));
            if (!o.good())
                return falha(Filuna::tr("Não deu para gravar a versão nova no computador."));
        }
        corpo.clear();
        corpo.shrink_to_fit();
        std::string sha;
        if (!filuna_correcao::sha256_do_arquivo(zip.wstring(), sha) || sha != d.zip_sha256) {
            fs::remove(zip, ec);
            return falha(Filuna::tr("A versão nova chegou diferente da assinada. Nada foi trocado."));
        }
        fs::remove_all(nova, ec);
        fs::remove_all(tmp, ec);
        if (!extract_archive_confined(zip.string(), tmp.string())) {
            fs::remove_all(tmp, ec);
            return falha(Filuna::tr("Não deu para abrir o pacote da versão nova."));
        }
        // o pacote pode vir com uma pasta por fora: a raiz é onde está o executável
        fs::path raiz = tmp;
        if (!fs::exists(raiz / nome_do_exe(), ec)) {
            fs::path unica;
            int      n = 0;
            for (fs::directory_iterator it(tmp, ec), fim; !ec && it != fim; it.increment(ec))
                if (fs::is_directory(it->path(), ec))
                    unica = it->path(), ++n;
            if (n == 1 && fs::exists(unica / nome_do_exe(), ec))
                raiz = unica;
        }
        if (!fs::exists(raiz / nome_do_exe(), ec) || !fs::exists(raiz / "OrcaSlicer.dll", ec)) {
            fs::remove_all(tmp, ec);
            return falha(Filuna::tr("O pacote da versão nova não tem o programa."));
        }
        // a versão nova continua sendo a do administrador (marcador e ícone vêm no pacote; se faltar, copia o de agora)
        for (const char* f : {"filuna-admin.txt", "filuna-admin.ico"})
            if (!fs::exists(raiz / f, ec) && fs::exists(prog / f, ec))
                fs::copy_file(prog / f, raiz / f, ec);
        fs::rename(raiz, nova, ec);
        if (ec) {
            fs::remove_all(tmp, ec);
            return falha(Filuna::tr("Não deu para preparar a pasta da versão nova."));
        }
        fs::remove_all(tmp, ec);
        fs::remove(zip, ec);
        g_ocupado = false;
        json pronto = v;
        pronto["estado"] = "pronta";
        definir_versao(pronto);
        BOOST_LOG_TRIVIAL(info) << "Filuna Admin: versão " << d.versao << " (" << d.build << ") conferida e pronta para trocar";
    }).detach();
}
#endif

json exigir_ligado()
{
    const Sessao s = sessao_atual();
    if (s.token.empty())
        throw std::runtime_error(Filuna::tr("Entre no modo Admin primeiro (confirmação no app Filuna Admin)."));
    return {{"token", s.token}};
}

} // namespace

bool instalacao_admin()
{
#ifdef _WIN32
    static const bool sim = [] {
        wchar_t caminho[MAX_PATH + 1] = {0};
        const DWORD n = GetModuleFileNameW(nullptr, caminho, MAX_PATH);
        if (n == 0 || n >= MAX_PATH)
            return false;
        std::wstring pasta(caminho, n);
        pasta.erase(pasta.find_last_of(L"\\/") + 1);
        return filuna_correcao::instalacao_admin(pasta);
    }();
    return sim;
#else
    return false;
#endif
}

const char* pasta_de_dados() { return instalacao_admin() ? "FilunaAdmin" : FILUNA_DATA_DIR_NAME; }

wxString nome_do_programa() { return instalacao_admin() ? wxString(NOME_ADMIN) : wxString(SLIC3R_APP_FULL_NAME); }

void aplicar_icone(wxTopLevelWindow* janela)
{
    if (janela == nullptr || !instalacao_admin())
        return;
    boost::system::error_code ec;
    fs::path                  ico = pasta_do_programa() / "filuna-admin.ico";
    if (!fs::exists(ico, ec))
        ico = fs::path(resources_dir()) / "images" / "filuna-admin.ico";
    if (!fs::exists(ico, ec))
        return;
    wxIconBundle icones(wxString::FromUTF8(ico.string()), wxBITMAP_TYPE_ICO);
    if (icones.IsOk() && !icones.IsEmpty())
        janela->SetIcons(icones);
}

bool ligado() { return instalacao_admin() && !sessao_atual().token.empty(); }

json api(const std::string& metodo, const std::string& rota, const json& corpo)
{
    if (!instalacao_admin())
        throw std::runtime_error("indisponível");
    // Só a API do app Filuna Admin (/api/admin/v1). O token fica aqui no C++, nunca vai para a página.
    static const char* PERMITIDOS = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789/_-.?=&%+:,";
    if ((metodo != "GET" && metodo != "POST") || rota.empty() || rota[0] != '/' || rota.size() > 600 || !so(rota, PERMITIDOS) ||
        rota.find("..") != std::string::npos || rota.find("//") != std::string::npos || rota.rfind("/slicer/entrar", 0) == 0 ||
        rota.substr(0, rota.find('?')).find('%') != std::string::npos) // % só na busca: no caminho escondia ".." e /slicer/entrar
        throw std::runtime_error(Filuna::tr("Pedido não permitido."));
    const std::string token = exigir_ligado().value("token", std::string());
    const Resposta    r     = chamar(metodo, rota, token, metodo == "POST" ? (corpo.is_object() ? corpo : json::object()) : json());
    if (r.status == 401) { // token revogado em Aparelhos no app, ou a pessoa saiu da equipe
        trocar_sessao(Sessao());
        avisar_estado();
        throw std::runtime_error(Filuna::tr("A entrada no modo Admin acabou. Entre de novo."));
    }
    if (r.status < 200 || r.status >= 300)
        throw std::runtime_error(r.erro.empty() ? Filuna::tr("O servidor Filuna recusou o pedido.") : r.erro);
    return r.corpo.is_discarded() || r.corpo.is_null() ? json::object() : r.corpo;
}

std::optional<json> acao(const std::string& nome, const json& d)
{
    if (!instalacao_admin() || nome.rfind("admin.", 0) != 0)
        return std::nullopt; // versão da loja: nada disto existe

    if (nome == "admin.estado")
        return estado();

    if (nome == "admin.entrar") {
        const std::string token_slicer = token_do_slicer();
        if (token_slicer.empty())
            throw std::runtime_error(Filuna::tr("Entre primeiro na sua conta Filuna da equipe (Meu espaço)."));
        int geracao = 0;
        {
            std::lock_guard<std::mutex> g(g_trava);
            geracao  = ++g_pedido.geracao;
            g_pedido = Pedido();
            g_pedido.geracao = geracao, g_pedido.estado = "pedindo", g_pedido.criado = std::time(nullptr);
        }
        const std::string aparelho = wxGetHostName().ToUTF8().data();
        std::thread([geracao, token_slicer, aparelho] {
            const Resposta r = chamar("POST", "/slicer/entrar", token_slicer, json{{"aparelho", aparelho}});
            {
                std::lock_guard<std::mutex> g(g_trava);
                if (g_pedido.geracao != geracao)
                    return;
                if (r.status == 200 && r.corpo.is_object() && r.corpo.value("pedido", 0) > 0) {
                    g_pedido.id     = r.corpo.value("pedido", 0);
                    g_pedido.nonce  = r.corpo.value("nonce", std::string());
                    g_pedido.estado = "esperando";
                    g_pedido.criado = std::time(nullptr);
                } else {
                    g_pedido.estado = "erro";
                    g_pedido.erro   = r.status == 403 ? Filuna::tr("Esta conta não é da equipe Filuna.") : r.erro;
                }
            }
            avisar_estado();
            std::lock_guard<std::mutex> g(g_trava);
            if (g_pedido.geracao == geracao && g_pedido.id > 0)
                vigiar_pedido(geracao, g_pedido.id, g_pedido.nonce, token_slicer);
        }).detach();
        return estado();
    }

    if (nome == "admin.codigo") {
        std::string codigo;
        for (char c : d.value("codigo", std::string()))
            if (c >= '0' && c <= '9')
                codigo.push_back(c);
        if (codigo.size() != 6)
            throw std::runtime_error(Filuna::tr("Digite os 6 números que aparecem no app Filuna Admin."));
        int pid = 0, geracao = 0;
        std::string nonce;
        {
            std::lock_guard<std::mutex> g(g_trava);
            pid = g_pedido.id, geracao = g_pedido.geracao, nonce = g_pedido.nonce;
        }
        if (pid <= 0)
            throw std::runtime_error(Filuna::tr("Peça a entrada primeiro."));
        const std::string token_slicer = token_do_slicer();
        std::thread([pid, geracao, nonce, codigo, token_slicer] {
            const Resposta r = chamar("POST", "/slicer/entrar/" + std::to_string(pid), token_slicer, json{{"codigo", codigo}}, nonce);
            if (r.status == 200 && r.corpo.is_object() && r.corpo.value("estado", std::string()) == "aprovado" && r.corpo.contains("token")) {
                entrou(r.corpo, token_slicer);
            } else {
                std::lock_guard<std::mutex> g(g_trava);
                if (g_pedido.geracao == geracao)
                    g_pedido.erro = r.erro.empty() ? Filuna::tr("O código não foi aceito.") : r.erro;
            }
            avisar_estado();
        }).detach();
        return json::object();
    }

    if (nome == "admin.cancelar") {
        std::lock_guard<std::mutex> g(g_trava);
        const int geracao = g_pedido.geracao + 1;
        g_pedido          = Pedido();
        g_pedido.geracao  = geracao;
        return json::object();
    }

    if (nome == "admin.invalido") { // a API disse 401: o token foi revogado (Aparelhos no app) ou a conta mudou
        trocar_sessao(Sessao());
        avisar_estado();
        return json::object();
    }

    if (nome == "admin.sair") {
        const Sessao s = sessao_atual();
        trocar_sessao(Sessao());
        if (!s.token.empty())
            std::thread([s] { chamar("POST", "/sair", s.token); }).detach();
        avisar_estado();
        return json::object();
    }

#ifdef _WIN32
    if (nome == "admin.versao.ver") {
        const std::string token = exigir_ligado().value("token", std::string());
        definir_versao({{"estado", "verificando"}});
        verificar_versao(token);
        return json::object();
    }

    if (nome == "admin.versao.baixar") {
        const std::string token = exigir_ligado().value("token", std::string());
        json v;
        {
            std::lock_guard<std::mutex> g(g_trava);
            v = g_versao;
        }
        if (v.value("estado", std::string()) != "disponivel")
            throw std::runtime_error(Filuna::tr("Procure a versão nova primeiro."));
        if (g_ocupado.exchange(true))
            throw std::runtime_error(Filuna::tr("A versão nova já está sendo baixada."));
        v["estado"] = "baixando";
        definir_versao(v);
        baixar_versao(token, v);
        return json::object();
    }

    if (nome == "admin.versao.trocar" || nome == "admin.versao.voltar") {
        const bool trocar = nome == "admin.versao.trocar";
        json       v;
        {
            std::lock_guard<std::mutex> g(g_trava);
            v = g_versao;
        }
        boost::system::error_code ec;
        const fs::path            prog = pasta_do_programa();
        if (trocar) {
            exigir_ligado();
            DocVersao doc; // confere de novo: a assinatura e a pasta pronta, logo antes de perguntar
            if (v.value("estado", std::string()) != "pronta" || !fs::is_directory(fs::path(prog.string() + ".nova"), ec) ||
                !filuna_correcao::assinatura_confere(v.value("documento", std::string()), v.value("assinatura", std::string())) ||
                !ler_doc(v.value("documento", std::string()), doc))
                throw std::runtime_error(Filuna::tr("A versão nova não está pronta."));
        } else if (!fs::is_directory(fs::path(prog.string() + ".anterior"), ec))
            throw std::runtime_error(Filuna::tr("Não há versão anterior guardada."));
        // pergunta antes de trocar (pedido do roteiro): o programa fecha e abre de novo
        const wxString pergunta =
            trocar ? wxString::Format(Filuna::trw("Trocar o Filuna Slicer Admin para a versão %s?\n\nO programa fecha e abre de novo na versão nova. "
                                                  "A versão de agora fica guardada e dá para voltar para ela."),
                                      wxString::FromUTF8(v.value("versao", std::string()))) :
                     Filuna::trw("Voltar o Filuna Slicer Admin para a versão anterior?\n\nO programa fecha e abre de novo na versão anterior. "
                                 "A versão de agora fica guardada no lugar dela.");
        wxMessageDialog dlg(wxGetApp().mainframe, pergunta, NOME_ADMIN, wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION);
        dlg.SetYesNoLabels(trocar ? Filuna::trw("Trocar agora") : Filuna::trw("Voltar agora"), Filuna::trw("Agora não"));
        if (dlg.ShowModal() != wxID_YES)
            return json{{"cancelado", true}};
        std::string erro;
        if (!lancar_troca(trocar ? "trocar" : "voltar", erro))
            throw std::runtime_error(erro);
        wxGetApp().CallAfter([] {
            if (wxGetApp().mainframe != nullptr)
                wxGetApp().mainframe->filuna_fechar_de_vez(); // fecha de verdade (não vai para a bandeja), para a troca acontecer
        });
        return json{{"fechando", true}};
    }
#endif

    return std::nullopt;
}

}}} // namespace Slic3r::GUI::FilunaAdmin
