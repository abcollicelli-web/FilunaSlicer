#include "FilunaTerminal.hpp"

#include "libslic3r/Utils.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/convert.hpp>
#include <boost/nowide/fstream.hpp>
#include <boost/log/trivial.hpp>

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>
#include <algorithm>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Slic3r { namespace GUI { namespace FilunaTerminal {

namespace fs = boost::filesystem;

namespace {

// Servidor fixo: filuna3d.com (217.160.244.173), chave ECDSA do servidor = /etc/ssh/ssh_host_ecdsa_key.pub,
// SHA256:5FS29oCZaV2aq+UfK4y5AdGVSjXkW8rhLXneGBLbdgo. A mesma que o app Filuna Admin fixa.
const char* HOST       = "filuna3d.com";
const char* IP         = "217.160.244.173";
const char* CHAVE_HOST = "ecdsa-sha2-nistp256 AAAAE2VjZHNhLXNoYTItbmlzdHAyNTYAAAAIbmlzdHAyNTYAAABBBAP9XBPaGLfx0Dp+WBGb29eB2Q/j/q+qcNU9ddYK6WJRpoLVIg+eRAhdwLHu1boty3AUVDA3RlgKEyeyJwgw/is=";
// No servidor: carrega o ~/.bashrc e marca o começo e o fim de cada comando (OSC 133), para a tela montar os blocos.
const char* RCFILE     = "/usr/local/share/filuna/terminal-bashrc";

fs::path pasta() { return fs::path(data_dir()) / "filuna-servidor"; }
fs::path arq_chave() { return pasta() / "chave"; }
fs::path arq_hosts() { return pasta() / "known_hosts"; }

#ifdef _WIN32
fs::path openssh(const wchar_t* exe)
{
    wchar_t sys[MAX_PATH] = {};
    GetSystemDirectoryW(sys, MAX_PATH);   // C:\Windows\System32 (programa de 64 bits: sem redirecionamento)
    fs::path p = fs::path(sys) / L"OpenSSH" / exe;
    return fs::exists(p) ? p : fs::path();
}
#endif

std::string ler(const fs::path& p)
{
    boost::nowide::ifstream f(p.string(), std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::string aspas(const std::string& s) { return "\"" + s + "\""; }

#ifdef _WIN32
// ConPTY é do Windows 10 1809 em diante: procurado na hora, para o programa abrir mesmo onde não existe.
using HPC = void*;
typedef HRESULT(WINAPI* FnCriar)(COORD, HANDLE, HANDLE, DWORD, HPC*);
typedef HRESULT(WINAPI* FnTamanho)(HPC, COORD);
typedef void(WINAPI* FnFechar)(HPC);
#ifndef PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE
#define PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE 0x00020016
#endif

struct ConPty
{
    FnCriar   criar{nullptr};
    FnTamanho tamanho{nullptr};
    FnFechar  fechar{nullptr};
    ConPty()
    {
        if (HMODULE k = GetModuleHandleW(L"kernel32.dll")) {
            criar   = (FnCriar) GetProcAddress(k, "CreatePseudoConsole");
            tamanho = (FnTamanho) GetProcAddress(k, "ResizePseudoConsole");
            fechar  = (FnFechar) GetProcAddress(k, "ClosePseudoConsole");
        }
    }
    bool ok() const { return criar && tamanho && fechar; }
};
const ConPty& conpty()
{
    static ConPty c;
    return c;
}
#endif

struct Sessao
{
    int               id{0};
    std::atomic<bool> viva{true};
    std::mutex        m;
#ifdef _WIN32
    HPC                 pc{nullptr};
    HANDLE              entrada{INVALID_HANDLE_VALUE};   // o que escrevemos vai para o programa
    HANDLE              saida{INVALID_HANDLE_VALUE};     // o que o programa escreve
    PROCESS_INFORMATION pi{};
#endif
};

std::mutex                              g_trava;
std::map<int, std::shared_ptr<Sessao>>  g_sessoes;
int                                     g_proximo = 0;

std::shared_ptr<Sessao> achar(int id)
{
    std::lock_guard<std::mutex> g(g_trava);
    auto it = g_sessoes.find(id);
    return it == g_sessoes.end() ? nullptr : it->second;
}

} // namespace

Info preparar()
{
    Info i;
    i.pasta = pasta().string();
#ifdef _WIN32
    if (!conpty().ok()) {
        i.erro = "Este Windows é antigo demais para o terminal (precisa do Windows 10 de outubro de 2018 em diante).";
        return i;
    }
    if (openssh(L"ssh.exe").empty() || openssh(L"ssh-keygen.exe").empty()) {
        i.erro = "O Cliente OpenSSH do Windows não está instalado. Abra Configurações › Sistema › Recursos opcionais, "
                 "adicione \"Cliente OpenSSH\" e volte aqui.";
        return i;
    }
    try {
        fs::create_directories(pasta());
        // known_hosts fixo: só este servidor, com esta chave
        boost::nowide::ofstream f(arq_hosts().string(), std::ios::binary | std::ios::trunc);
        f << HOST << "," << IP << " " << CHAVE_HOST << "\n";
    } catch (const std::exception& e) {
        i.erro = std::string("Não deu para preparar a pasta do terminal: ") + e.what();
        return i;
    }
    i.pronto    = true;
    i.tem_chave = fs::exists(arq_chave()) && fs::exists(fs::path(arq_chave().string() + ".pub"));
    if (i.tem_chave) {
        std::string pub = ler(fs::path(arq_chave().string() + ".pub"));
        while (!pub.empty() && (pub.back() == '\n' || pub.back() == '\r' || pub.back() == ' '))
            pub.pop_back();
        i.chave_publica = pub;
    }
#else
    i.erro = "O terminal do servidor funciona no Filuna Slicer para Windows.";
#endif
    return i;
}

int abrir(const std::string& modo, int colunas, int linhas, Saida saida, Fim fim, std::string& erro)
{
#ifdef _WIN32
    const Info info = preparar();
    if (!info.pronto) {
        erro = info.erro;
        return 0;
    }
    std::wstring linha;
    if (modo == "chave") {
        if (info.tem_chave) {
            erro = "Este PC já tem uma chave.";
            return 0;
        }
        wchar_t pc[MAX_COMPUTERNAME_LENGTH + 1] = {};
        DWORD   n                               = MAX_COMPUTERNAME_LENGTH + 1;
        GetComputerNameW(pc, &n);
        linha = boost::nowide::widen(aspas(openssh(L"ssh-keygen.exe").string()) + " -t ecdsa -b 256 -C " +
                                     aspas("filuna-slicer-" + boost::nowide::narrow(pc)) + " -f " + aspas(arq_chave().string()));
    } else if (modo == "ssh") {
        if (!info.tem_chave) {
            erro = "Crie a chave deste PC primeiro.";
            return 0;
        }
        linha = boost::nowide::widen(aspas(openssh(L"ssh.exe").string()) + " -i " + aspas(arq_chave().string()) +
                                     " -o IdentitiesOnly=yes -o " + aspas("UserKnownHostsFile=" + arq_hosts().string()) +
                                     " -o StrictHostKeyChecking=yes -o HostKeyAlgorithms=ecdsa-sha2-nistp256"
                                     " -o ServerAliveInterval=20 -o ServerAliveCountMax=3 -o ConnectTimeout=12 -o LogLevel=ERROR"
                                     " -t root@" + std::string(HOST) + " " + aspas(std::string("bash --rcfile ") + RCFILE + " -i"));
    } else {
        erro = "Modo desconhecido.";
        return 0;
    }

    auto s = std::make_shared<Sessao>();
    HANDLE in_r = INVALID_HANDLE_VALUE, out_w = INVALID_HANDLE_VALUE;
    if (!CreatePipe(&in_r, &s->entrada, nullptr, 0) || !CreatePipe(&s->saida, &out_w, nullptr, 0)) {
        erro = "Não deu para abrir o terminal (canal).";
        return 0;
    }
    COORD tam{SHORT(std::max(20, colunas)), SHORT(std::max(5, linhas))};
    if (FAILED(conpty().criar(tam, in_r, out_w, 0, &s->pc))) {
        CloseHandle(in_r); CloseHandle(out_w); CloseHandle(s->entrada); CloseHandle(s->saida);
        erro = "Não deu para abrir o terminal (console).";
        return 0;
    }
    CloseHandle(in_r);   // o console ficou com as cópias dele
    CloseHandle(out_w);

    SIZE_T tam_lista = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &tam_lista);
    std::vector<char>   lista(tam_lista);
    STARTUPINFOEXW      si{};
    si.StartupInfo.cb   = sizeof(STARTUPINFOEXW);
    si.lpAttributeList  = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(lista.data());
    if (!InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &tam_lista) ||
        !UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, s->pc, sizeof(s->pc), nullptr, nullptr)) {
        conpty().fechar(s->pc); CloseHandle(s->entrada); CloseHandle(s->saida);
        erro = "Não deu para abrir o terminal (atributos).";
        return 0;
    }
    std::vector<wchar_t> cmd(linha.begin(), linha.end());
    cmd.push_back(0);
    const BOOL criado = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT,
                                       nullptr, nullptr, &si.StartupInfo, &s->pi);
    DeleteProcThreadAttributeList(si.lpAttributeList);
    if (!criado) {
        conpty().fechar(s->pc); CloseHandle(s->entrada); CloseHandle(s->saida);
        erro = "Não deu para iniciar o ssh do Windows (erro " + std::to_string(GetLastError()) + ").";
        return 0;
    }
    {
        std::lock_guard<std::mutex> g(g_trava);
        s->id = ++g_proximo;
        g_sessoes[s->id] = s;
    }
    BOOST_LOG_TRIVIAL(info) << "Filuna terminal: sessão " << s->id << " (" << modo << ") aberta";

    // leitura: tudo o que o programa escreve vai para a tela
    std::thread([s, saida] {
        std::vector<char> buf(16384);
        DWORD n = 0;
        while (ReadFile(s->saida, buf.data(), DWORD(buf.size()), &n, nullptr) && n > 0)
            saida(s->id, std::string(buf.data(), n));
    }).detach();
    // fim: o programa terminou (saiu do servidor, caiu, ou a chave ficou pronta)
    std::thread([s, fim] {
        WaitForSingleObject(s->pi.hProcess, INFINITE);
        DWORD codigo = 0;
        GetExitCodeProcess(s->pi.hProcess, &codigo);
        {
            std::lock_guard<std::mutex> g(s->m);
            s->viva = false;
            if (s->pc) { conpty().fechar(s->pc); s->pc = nullptr; }   // encerra a leitura
            CloseHandle(s->entrada); s->entrada = INVALID_HANDLE_VALUE;
            CloseHandle(s->pi.hProcess); CloseHandle(s->pi.hThread);
        }
        {
            std::lock_guard<std::mutex> g(g_trava);
            g_sessoes.erase(s->id);
        }
        fim(s->id, int(codigo));
    }).detach();
    return s->id;
#else
    (void) modo; (void) colunas; (void) linhas; (void) saida; (void) fim;
    erro = "O terminal do servidor funciona no Filuna Slicer para Windows.";
    return 0;
#endif
}

void escrever(int id, const std::string& bytes)
{
#ifdef _WIN32
    if (auto s = achar(id)) {
        std::lock_guard<std::mutex> g(s->m);
        DWORD n = 0;
        if (s->viva && s->entrada != INVALID_HANDLE_VALUE)
            WriteFile(s->entrada, bytes.data(), DWORD(bytes.size()), &n, nullptr);
    }
#else
    (void) id; (void) bytes;
#endif
}

void tamanho(int id, int colunas, int linhas)
{
#ifdef _WIN32
    if (auto s = achar(id)) {
        std::lock_guard<std::mutex> g(s->m);
        if (s->viva && s->pc)
            conpty().tamanho(s->pc, COORD{SHORT(std::max(20, colunas)), SHORT(std::max(5, linhas))});
    }
#else
    (void) id; (void) colunas; (void) linhas;
#endif
}

void fechar(int id)
{
#ifdef _WIN32
    if (auto s = achar(id)) {
        std::lock_guard<std::mutex> g(s->m);
        if (s->viva)
            TerminateProcess(s->pi.hProcess, 0);   // a thread de fim limpa o resto
    }
#else
    (void) id;
#endif
}

void fechar_todas()
{
    std::vector<int> ids;
    {
        std::lock_guard<std::mutex> g(g_trava);
        for (auto& [id, s] : g_sessoes)
            ids.push_back(id);
    }
    for (int id : ids)
        fechar(id);
}

}}} // namespace Slic3r::GUI::FilunaTerminal
