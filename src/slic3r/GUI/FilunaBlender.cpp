#include "FilunaBlender.hpp"
#include "CAD/DesignPanel.hpp"
#include "MainFrame.hpp"

#include "FilunaPanel.hpp"
#include "GUI_App.hpp"
#include "Plater.hpp"
#include "libslic3r/Utils.hpp"
#include "slic3r/Filuna/FilunaCalculos.hpp"
#include "libslic3r/miniz_extension.hpp"

#include <curl/curl.h>
#include <boost/filesystem.hpp>
#include <boost/log/trivial.hpp>
#include <boost/nowide/convert.hpp>
#include <boost/nowide/cstdio.hpp>
#include <boost/nowide/fstream.hpp>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <atomic>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <iterator>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace Slic3r { namespace GUI { namespace FilunaBlender {

using json   = nlohmann::json;
namespace fs = boost::filesystem;

namespace {

// Blender 4.5 LTS (suporte até julho de 2027), versão portátil oficial (Windows x64; no Linux, para o servidor de teste).
constexpr const char* VERSAO = "4.5.18";
#ifdef _WIN32
constexpr const char* URL    = "https://download.blender.org/release/Blender4.5/blender-4.5.18-windows-x64.zip";
constexpr const char* SHA256 = "a30713554b8fe83e92114d7792a75cbc5204333b6edd886852c82195572a6c34";
constexpr const char* PASTA_ZIP = "blender-4.5.18-windows-x64";
constexpr const char* EXT_PACOTE = ".zip";
constexpr const char* EXE = "blender.exe";
#else
constexpr const char* URL    = "https://download.blender.org/release/Blender4.5/blender-4.5.18-linux-x64.tar.xz";
constexpr const char* SHA256 = "1109ac2261edee8d1074283ddefc6f150a7590e1d6c73ac00144ce64cc81ffad";
constexpr const char* PASTA_ZIP = "blender-4.5.18-linux-x64";
constexpr const char* EXT_PACOTE = ".tar.xz";
constexpr const char* EXE = "blender";
#endif
// sha256 do roteiro resources/filuna/blender/filuna_blender.py (sem \r); lab/blender/test_filuna_blender.py confere
constexpr const char* SHA_ROTEIRO = "0cf0f5de762494351ffa10851655a6f4b94a3d636fb2bf1274181e3a841182b5";
constexpr double      MEMORIA_MIN_GB = 8.0;   // abaixo disso funciona, mas avisa que pode ficar lento
constexpr double      ESPACO_MIN_GB  = 2.0;   // zip + pasta aberta
constexpr int         LIMITE_S       = 180;   // um pedido não pode passar disso

std::mutex        g_m;
std::atomic<bool> g_baixando{false};
std::atomic<bool> g_cancelar{false};
json              g_progresso = json::object();
long long         g_tamanho   = -1;          // tamanho real do download (HEAD), lido uma vez

fs::path pasta() { return fs::path(data_dir()) / "filuna" / "blender"; }
fs::path exe() { return pasta() / PASTA_ZIP / EXE; }
bool     instalado()
{
    boost::system::error_code ec;
    return fs::exists(exe(), ec) && fs::exists(pasta() / "instalado.txt", ec);
}

void avisar(const json& j)
{
    {
        std::lock_guard<std::mutex> l(g_m);
        g_progresso = j;
    }
    FilunaPanel::broadcast("blender.progresso", j);
}

double memoria_gb()
{
#ifdef _WIN32
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof(m);
    if (::GlobalMemoryStatusEx(&m))
        return double(m.ullTotalPhys) / (1024. * 1024. * 1024.);
    return 0.;
#else
    const long p = sysconf(_SC_PHYS_PAGES), t = sysconf(_SC_PAGE_SIZE);
    return p > 0 && t > 0 ? double(p) * double(t) / (1024. * 1024. * 1024.) : 0.;
#endif
}

double espaco_gb()
{
    boost::system::error_code ec;
    fs::create_directories(pasta(), ec);
    const fs::space_info s = fs::space(pasta(), ec);
    return ec ? 0. : double(s.available) / (1024. * 1024. * 1024.);
}

size_t escrever(char* p, size_t t, size_t n, void* f) { return std::fwrite(p, t, n, static_cast<FILE*>(f)); }
size_t ignorar(char*, size_t t, size_t n, void*) { return t * n; }

int progresso_cb(void*, curl_off_t total, curl_off_t feito, curl_off_t, curl_off_t)
{
    static auto ultimo = std::chrono::steady_clock::now();
    const auto  agora  = std::chrono::steady_clock::now();
    if (agora - ultimo > std::chrono::milliseconds(500)) {
        ultimo = agora;
        avisar({{"etapa", "baixando"}, {"feito", (long long) feito}, {"total", (long long) total}});
    }
    return g_cancelar ? 1 : 0;
}

long long tamanho_real()
{
    if (g_tamanho >= 0)
        return g_tamanho;
    CURL* c = curl_easy_init();
    if (c == nullptr)
        return -1;
    curl_easy_setopt(c, CURLOPT_URL, URL);
    curl_easy_setopt(c, CURLOPT_NOBODY, 1L);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 15L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, ignorar);
    curl_off_t t = -1;
    if (curl_easy_perform(c) == CURLE_OK)
        curl_easy_getinfo(c, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &t);
    curl_easy_cleanup(c);
    g_tamanho = (long long) t;
    return g_tamanho;
}

std::string baixar_zip(const fs::path& destino)
{
    FILE* f = boost::nowide::fopen(destino.string().c_str(), "wb");
    if (f == nullptr)
        return "não deu para gravar na pasta de dados do Filuna";
    CURL* c = curl_easy_init();
    curl_easy_setopt(c, CURLOPT_URL, URL);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, escrever);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, f);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, progresso_cb);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 30L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1024L);   // parado por 60 s: desiste
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 60L);
    const CURLcode r = curl_easy_perform(c);
    long status = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(c);
    std::fclose(f);
    if (g_cancelar)
        return "cancelado";
    if (r != CURLE_OK || status != 200)
        return "o download parou (" + std::string(curl_easy_strerror(r)) + ", HTTP " + std::to_string(status) + ")";
    return {};
}

std::string extrair(const fs::path& zip)
{
#ifndef _WIN32
    // Linux (servidor de teste): o pacote oficial é .tar.xz; o tar do sistema abre na pasta de dados do Filuna
    avisar({{"etapa", "abrindo"}, {"feito", 0}, {"total", 1}});
    const std::string cmd = "tar -xJf '" + zip.string() + "' -C '" + pasta().string() + "'";
    return std::system(cmd.c_str()) == 0 ? std::string() : std::string("não deu para abrir o Blender na pasta de dados");
#endif
    mz_zip_archive a{};
    if (!open_zip_reader(&a, zip.string()))
        return "o arquivo do Blender veio estragado";
    const mz_uint n = mz_zip_reader_get_num_files(&a);
    std::string   erro;
    for (mz_uint i = 0; i < n && erro.empty(); ++i) {
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(&a, i, &st)) {
            erro = "o arquivo do Blender veio estragado";
            break;
        }
        const std::string nome = st.m_filename;
        if (nome.empty() || nome.front() == '/' || nome.find("..") != std::string::npos || nome.find(':') != std::string::npos) {
            erro = "o arquivo do Blender tem um caminho inválido";
            break;
        }
        const fs::path alvo = pasta() / nome;
        boost::system::error_code ec;
        if (mz_zip_reader_is_file_a_directory(&a, i)) {
            fs::create_directories(alvo, ec);
            continue;
        }
        fs::create_directories(alvo.parent_path(), ec);
        if (!mz_zip_reader_extract_to_file(&a, i, alvo.string().c_str(), 0))
            erro = "não deu para abrir o Blender na pasta de dados";
        if (i % 200 == 0)
            avisar({{"etapa", "abrindo"}, {"feito", (long long) i}, {"total", (long long) n}});
        if (g_cancelar)
            erro = "cancelado";
    }
    close_zip_reader(&a);
    return erro;
}

void instalar()
{
    g_cancelar = false;
    const fs::path zip = pasta() / (std::string(PASTA_ZIP) + EXT_PACOTE);
    boost::system::error_code ec;
    fs::create_directories(pasta(), ec);
    std::string erro = baixar_zip(zip);
    if (erro.empty()) {
        avisar({{"etapa", "conferindo"}});
        if (Filuna::sha256_de_arquivo(zip.string()) != SHA256)
            erro = "o arquivo baixado não confere com o publicado pelo Blender (download incompleto ou alterado)";
    }
    if (erro.empty())
        erro = extrair(zip);
    fs::remove(zip, ec);
    if (erro.empty() && !fs::exists(exe(), ec))
        erro = "o Blender não ficou no lugar esperado";
    if (erro.empty()) {
        boost::nowide::ofstream(pasta() / "instalado.txt") << VERSAO;
        avisar({{"etapa", "pronto"}, {"ok", true}});
    } else {
        fs::remove_all(pasta() / PASTA_ZIP, ec);
        BOOST_LOG_TRIVIAL(warning) << "Filuna Blender: " << erro;
        avisar({{"etapa", "erro"}, {"ok", false}, {"erro", erro}});
    }
    g_baixando = false;
}

int rodar(const std::vector<std::string>& args, int limite_s)
{
#ifdef _WIN32
    std::wstring linha = L"\"" + boost::nowide::widen(exe().string()) + L"\"";
    for (const std::string& a : args)
        linha += L" \"" + boost::nowide::widen(a) + L"\"";
    STARTUPINFOW        si{};
    PROCESS_INFORMATION pi{};
    si.cb = sizeof(si);
    std::vector<wchar_t> buf(linha.begin(), linha.end());
    buf.push_back(0);
    if (!::CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, nullptr, &si, &pi))
        return -1;
    const DWORD w = ::WaitForSingleObject(pi.hProcess, DWORD(limite_s) * 1000u);
    DWORD       codigo = 1;
    if (w == WAIT_TIMEOUT)
        ::TerminateProcess(pi.hProcess, 2), codigo = 2;
    else
        ::GetExitCodeProcess(pi.hProcess, &codigo);
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
    return int(codigo);
#else
    // Linux (servidor de teste): mesmo pedido, com limite de tempo pelo timeout do sistema
    std::string linha = "timeout " + std::to_string(limite_s) + " '" + exe().string() + "'";
    for (const std::string& a : args)
        linha += " '" + a + "'";
    const int rc = std::system((linha + " > /dev/null 2>&1").c_str());
    return WIFEXITED(rc) ? (WEXITSTATUS(rc) == 124 ? 2 : WEXITSTATUS(rc)) : 1;
#endif
}

std::string ler(const fs::path& p)
{
    boost::nowide::ifstream f(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

json estado()
{
    const double mem = memoria_gb(), esp = espaco_gb();
    json avisos = json::array();
    if (mem > 0. && mem < MEMORIA_MIN_GB)
        avisos.push_back("Este computador tem " + std::to_string(int(mem + 0.5)) + " GB de memória. O Blender funciona, mas peças "
                         "grandes podem demorar. O recomendado é 8 GB ou mais.");
    if (esp > 0. && esp < ESPACO_MIN_GB)
        avisos.push_back("Pouco espaço livre no disco: o Blender precisa de cerca de 2 GB para baixar e abrir.");
    json p;
    {
        std::lock_guard<std::mutex> l(g_m);
        p = g_progresso;
    }
    return {{"instalado", instalado()},
            {"versao", VERSAO},
            {"baixando", g_baixando.load()},
            {"progresso", p},
            {"tamanho_bytes", tamanho_real()},
            {"memoria_gb", std::round(mem * 10.) / 10.},
            {"espaco_livre_gb", std::round(esp * 10.) / 10.},
            {"avisos", avisos},
            {"origem", "blender.org (oficial, GPL)"}};
}

} // namespace

json executar(const json& pedido)
{
    if (!instalado())
        throw std::runtime_error("O módulo Blender (beta) não está instalado. Instale em Ajuda › O que há de novo.");
    const fs::path roteiro = fs::path(resources_dir()) / "filuna" / "blender" / "filuna_blender.py";
    std::string    texto   = ler(roteiro);
    texto.erase(std::remove(texto.begin(), texto.end(), '\r'), texto.end());
    if (Filuna::sha256_hex(texto) != SHA_ROTEIRO)
        throw std::runtime_error("O roteiro do Blender do Filuna foi alterado: reinstale o Filuna.");
    const fs::path tmp = pasta() / "pedidos" / std::to_string(std::time(nullptr));
    boost::system::error_code ec;
    fs::create_directories(tmp, ec);
    const fs::path cop = tmp / "filuna_blender.py", ped = tmp / "pedido.json", stl = tmp / "peca.stl";
    boost::nowide::ofstream(cop, std::ios::binary) << texto;           // a cópia conferida é a que roda
    boost::nowide::ofstream(ped, std::ios::binary) << json{{"comandos", pedido.value("comandos", json::array())}}.dump();
    const int rc = rodar({"-b", "--factory-startup", "-noaudio", "--python", cop.string(), "--", ped.string(), stl.string()}, LIMITE_S);
    const json r = json::parse(ler(fs::path(stl.string() + ".json")), nullptr, false);
    if (!r.is_object() || !r.value("ok", false)) {
        const std::string motivo = r.is_object() ? r.value("erro", std::string()) : std::string();
        fs::remove_all(tmp, ec);
        throw std::runtime_error(!motivo.empty() ? motivo : rc == 2 ? "O Blender passou do tempo (3 minutos)." : "O Blender não terminou o pedido.");
    }
    // Onde a peça abre: o cliente escolhe ("design" ou "preparar"); sem escolha, abre onde ele está agora
    // (na aba Design vira um corpo do Filuna CAD; em qualquer outra aba vai para a mesa do Preparar).
    // (roda fora da tela: a aba é vista na hora de abrir, já na tela)
    const std::string pedido_destino = pedido.value("destino", std::string("onde_estou"));
    wxGetApp().CallAfter([stl, tmp, pedido_destino]() {
        std::string destino = pedido_destino;
        if (destino != "design" && destino != "preparar") {
            DesignPanel* dp = DesignPanel::if_built();
            destino = dp != nullptr && dp->IsShownOnScreen() ? "design" : "preparar";
        }
        bool aberto = false;
        if (destino == "design") {
            if (MainFrame* f = wxGetApp().mainframe)
                f->select_filuna_tab(TAB_ID_DESIGN);
            if (DesignPanel* dp = DesignPanel::if_built())
                aberto = dp->import_mesh_file(stl.string());
        }
        if (!aberto) {
            if (MainFrame* f = wxGetApp().mainframe)
                f->select_filuna_tab(TAB_ID_PREPARE);
            if (Plater* p = wxGetApp().plater())
                p->load_files(std::vector<fs::path>{stl}, LoadStrategy::LoadModel);
        }
        boost::system::error_code e2;
        fs::remove_all(tmp, e2);
    });
    return {{"ok", true}, {"pecas", r.value("pecas", json::array())}, {"destino", pedido_destino}};
}

std::optional<json> acao(const std::string& nome, const json& d)
{
    if (nome.rfind("blender.", 0) != 0)
        return std::nullopt;
    if (nome == "blender.estado")
        return estado();
    if (nome == "blender.baixar") {
        if (instalado())
            return json{{"ok", true}, {"instalado", true}};
        if (g_baixando.exchange(true))
            return json{{"ok", true}, {"baixando", true}};
        avisar({{"etapa", "baixando"}, {"feito", 0}, {"total", tamanho_real()}});
        std::thread(instalar).detach();
        return json{{"ok", true}, {"baixando", true}};
    }
    if (nome == "blender.cancelar") {
        g_cancelar = true;
        return json{{"ok", true}};
    }
    if (nome == "blender.remover") {
        if (g_baixando)
            throw std::runtime_error("Espere o download terminar ou cancele antes.");
        boost::system::error_code ec;
        fs::remove_all(pasta(), ec);
        return json{{"ok", !ec}};
    }
    if (nome == "blender.executar")
        return executar(d);
    return std::nullopt;
}

}}} // namespace Slic3r::GUI::FilunaBlender
