#include "FilunaProtegido.hpp"

#include "FilunaIdioma.hpp"
#include "libslic3r/Format/bbs_3mf.hpp"
#include "libslic3r/Utils.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <fstream>
#include <memory>
#include <vector>

#include <boost/filesystem/fstream.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/log/trivial.hpp>
#include <boost/nowide/convert.hpp>
#include <nlohmann/json.hpp>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <wx/base64.h>

#ifdef _WIN32
#include <windows.h>
#endif

namespace Slic3r { namespace GUI { namespace FilunaProtegido {

namespace {

namespace fs = boost::filesystem;
using json   = nlohmann::json;

const char       MARCA[]         = "FILUNAPROT1\n";
constexpr size_t TAM_MARCA       = sizeof(MARCA) - 1;
constexpr size_t TAM_SAL         = 16;
constexpr size_t TAM_NONCE       = 12;
constexpr size_t TAM_TAG         = 16;
constexpr size_t MAX_CABECALHO   = 8u * 1024u * 1024u;
constexpr size_t MAX_MINIATURA   = 2u * 1024u * 1024u;
constexpr size_t BLOCO           = 1u << 20;

// Segredo do programa: com o computador, forma a chave. Trocar faz os projetos protegidos já salvos não abrirem mais.
const unsigned char SEGREDO[32] = {0x56, 0x8f, 0xa9, 0xba, 0xea, 0xe3, 0x24, 0x90, 0xb0, 0x82, 0x16, 0xbe, 0x0d, 0xa8, 0x7e, 0x70,
                                   0xc2, 0x24, 0xbc, 0x7b, 0x67, 0x73, 0xb9, 0x8f, 0xe4, 0xea, 0xba, 0xfa, 0xd1, 0xaa, 0x84, 0xdf};

using Ctx = std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)>;

// MachineGuid do Windows: não muda ao reinstalar o Filuna (só ao reinstalar o Windows).
std::string id_do_pc()
{
    static const std::string id = [] {
#ifdef _WIN32
        wchar_t buf[128] = {};
        DWORD   tam      = sizeof(buf);
        // o programa é 64 bits: lê a chave de 64 bits, onde o Windows guarda o MachineGuid
        if (::RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", L"MachineGuid", RRF_RT_REG_SZ, nullptr, buf,
                           &tam) == ERROR_SUCCESS)
            return boost::nowide::narrow(buf);
#else
        std::ifstream f("/etc/machine-id");
        std::string   linha;
        if (std::getline(f, linha) && !linha.empty())
            return linha;
#endif
        BOOST_LOG_TRIVIAL(warning) << "Filuna protegido: sem id do computador";
        return std::string("sem-id");
    }();
    return id;
}

std::array<unsigned char, 32> sha256(const std::string& dados)
{
    std::array<unsigned char, 32> h{};
    unsigned int                  n = 0;
    EVP_Digest(dados.data(), dados.size(), h.data(), &n, EVP_sha256(), nullptr);
    return h;
}

// Só a impressão digital do computador vai no cabeçalho: dá para avisar "foi salvo em outro computador" sem expor o id.
std::string digital_do_pc()
{
    const auto h = sha256("filuna-pc|" + id_do_pc());
    static const char* hex = "0123456789abcdef";
    std::string        s;
    for (size_t i = 0; i < 8; ++i)
        s += {hex[h[i] >> 4], hex[h[i] & 15]};
    return s;
}

std::array<unsigned char, 32> chave(const unsigned char* sal)
{
    return sha256(std::string(reinterpret_cast<const char*>(SEGREDO), sizeof(SEGREDO)) + "|pc|" + id_do_pc() + "|" +
                  std::string(reinterpret_cast<const char*>(sal), TAM_SAL));
}

// Lê marca + cabeçalho. aad recebe os bytes autenticados; false = não é protegido ou está danificado.
bool ler_cabecalho(fs::ifstream& f, json& cabecalho, std::string& aad)
{
    char marca[TAM_MARCA];
    if (!f.read(marca, TAM_MARCA) || std::memcmp(marca, MARCA, TAM_MARCA) != 0)
        return false;
    unsigned char t[4];
    if (!f.read(reinterpret_cast<char*>(t), 4))
        return false;
    const uint32_t tam = uint32_t(t[0]) | uint32_t(t[1]) << 8 | uint32_t(t[2]) << 16 | uint32_t(t[3]) << 24;
    if (tam > MAX_CABECALHO)
        return false;
    std::string texto(tam, '\0');
    if (tam > 0 && !f.read(&texto[0], tam))
        return false;
    cabecalho = json::parse(texto, nullptr, false);
    aad       = std::string(marca, TAM_MARCA) + std::string(reinterpret_cast<char*>(t), 4) + texto;
    return cabecalho.is_object();
}

} // namespace

bool cifrado(const fs::path& arquivo)
{
    fs::ifstream f(arquivo, std::ios::binary);
    char         marca[TAM_MARCA];
    return f.read(marca, TAM_MARCA) && std::memcmp(marca, MARCA, TAM_MARCA) == 0;
}

fs::path temporario()
{
    const fs::path pasta = fs::path(data_dir()) / "filuna" / "protegidos";
    boost::system::error_code ec;
    fs::create_directories(pasta, ec);
    // Sobra de uma abertura interrompida (programa fechado no meio): some na primeira vez, se tiver mais de 1 hora.
    static bool limpou = false;
    if (!limpou) {
        limpou = true;
        const std::time_t agora = std::time(nullptr);
        for (fs::directory_iterator it(pasta, ec), fim; !ec && it != fim; it.increment(ec))
            if (it->path().filename().string().rfind("aberto-", 0) == 0 && agora - fs::last_write_time(it->path(), ec) > 3600)
                fs::remove(it->path(), ec);
    }
    unsigned char r[6] = {};
    RAND_bytes(r, sizeof(r));
    std::string nome = "aberto-" + std::to_string((long long) std::time(nullptr)) + "-";
    for (unsigned char c : r)
        nome += std::to_string(int(c % 36));
    return pasta / (nome + ".3mf");
}

std::string cifrar(const fs::path& claro, const fs::path& destino)
{
    const std::string falhou = Filuna::tr("Não consegui salvar o projeto protegido. Confira se a pasta existe e se o arquivo não está aberto em outro programa.");
    json cabecalho = {{"v", 1}, {"pc", digital_do_pc()}};
#ifdef _WIN32
    const std::string claro_u8 = boost::nowide::narrow(claro.wstring()); // o leitor do 3MF quer UTF-8
#else
    const std::string claro_u8 = claro.string();
#endif
    const std::string png = bbs_3mf_get_thumbnail(claro_u8.c_str());
    if (!png.empty() && png.size() <= MAX_MINIATURA)
        cabecalho["miniatura"] = std::string(wxBase64Encode(png.data(), png.size()).ToUTF8());
    const std::string texto = cabecalho.dump();
    const uint32_t    tam   = uint32_t(texto.size());
    const unsigned char t[4] = {(unsigned char) (tam & 255), (unsigned char) (tam >> 8 & 255), (unsigned char) (tam >> 16 & 255),
                                (unsigned char) (tam >> 24 & 255)};
    const std::string aad = std::string(MARCA, TAM_MARCA) + std::string(reinterpret_cast<const char*>(t), 4) + texto;

    unsigned char sal[TAM_SAL], nonce[TAM_NONCE];
    if (RAND_bytes(sal, TAM_SAL) != 1 || RAND_bytes(nonce, TAM_NONCE) != 1)
        return falhou;
    const auto k = chave(sal);

    fs::ifstream entrada(claro, std::ios::binary);
    // Grava ao lado e só então troca: uma falha no meio não estraga o projeto que já existia.
    fs::path parcial = destino;
    parcial += ".filuna-parcial";
    fs::ofstream   saida(parcial, std::ios::binary | std::ios::trunc);
    Ctx            ctx(EVP_CIPHER_CTX_new(), &EVP_CIPHER_CTX_free);
    int            n  = 0;
    bool           ok = entrada.good() && saida.good() && ctx &&
              EVP_EncryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1 &&
              EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, int(TAM_NONCE), nullptr) == 1 &&
              EVP_EncryptInit_ex(ctx.get(), nullptr, nullptr, k.data(), nonce) == 1 &&
              EVP_EncryptUpdate(ctx.get(), nullptr, &n, reinterpret_cast<const unsigned char*>(aad.data()), int(aad.size())) == 1;
    if (ok) {
        saida.write(aad.data(), std::streamsize(aad.size()));
        saida.write(reinterpret_cast<const char*>(sal), TAM_SAL);
        saida.write(reinterpret_cast<const char*>(nonce), TAM_NONCE);
    }
    std::vector<unsigned char> in(BLOCO), out(BLOCO + 32);
    while (ok && entrada) {
        entrada.read(reinterpret_cast<char*>(in.data()), std::streamsize(in.size()));
        const std::streamsize lidos = entrada.gcount();
        if (lidos <= 0)
            break;
        ok = EVP_EncryptUpdate(ctx.get(), out.data(), &n, in.data(), int(lidos)) == 1;
        if (ok)
            saida.write(reinterpret_cast<const char*>(out.data()), n);
    }
    unsigned char tag[TAM_TAG];
    ok = ok && !entrada.bad() && EVP_EncryptFinal_ex(ctx.get(), out.data(), &n) == 1 &&
         EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_GET_TAG, int(TAM_TAG), tag) == 1;
    if (ok) {
        saida.write(reinterpret_cast<const char*>(out.data()), n);
        saida.write(reinterpret_cast<const char*>(tag), TAM_TAG);
    }
    entrada.close(); // claro e destino podem ser o mesmo arquivo: o Windows não troca arquivo aberto
    saida.close();
    ok = ok && saida.good();
    boost::system::error_code ec;
    if (ok)
        fs::rename(parcial, destino, ec);
    if (!ok || ec) {
        BOOST_LOG_TRIVIAL(error) << "Filuna protegido: falhou ao cifrar " << destino.string() << " " << ec.message();
        fs::remove(parcial, ec);
        return falhou;
    }
    return std::string();
}

fs::path decifrar(const fs::path& arquivo, std::string& erro)
{
    const std::string danificado = Filuna::tr("Não consegui abrir o projeto protegido: o arquivo está danificado ou incompleto.");
    fs::ifstream f(arquivo, std::ios::binary);
    json         cabecalho;
    std::string  aad;
    if (!ler_cabecalho(f, cabecalho, aad) || cabecalho.value("v", 0) != 1) {
        erro = danificado;
        return {};
    }
    if (cabecalho.value("pc", std::string()) != digital_do_pc()) {
        erro = Filuna::tr("Este projeto protegido foi salvo em outro computador. Projetos com modelos da Filuna abrem só no computador em que foram salvos; abra o modelo de novo pelo Filuna para imprimir aqui.");
        return {};
    }
    unsigned char sal[TAM_SAL], nonce[TAM_NONCE], tag[TAM_TAG];
    if (!f.read(reinterpret_cast<char*>(sal), TAM_SAL) || !f.read(reinterpret_cast<char*>(nonce), TAM_NONCE)) {
        erro = danificado;
        return {};
    }
    const std::streamoff inicio = f.tellg();
    boost::system::error_code ec;
    const std::streamoff total = std::streamoff(fs::file_size(arquivo, ec));
    if (ec || total < inicio + std::streamoff(TAM_TAG)) {
        erro = danificado;
        return {};
    }
    std::streamoff resta = total - inicio - std::streamoff(TAM_TAG);
    f.seekg(total - std::streamoff(TAM_TAG));
    if (!f.read(reinterpret_cast<char*>(tag), TAM_TAG)) {
        erro = danificado;
        return {};
    }
    f.seekg(inicio);

    const auto     k   = chave(sal);
    const fs::path tmp = temporario();
    fs::ofstream   saida(tmp, std::ios::binary | std::ios::trunc);
    Ctx            ctx(EVP_CIPHER_CTX_new(), &EVP_CIPHER_CTX_free);
    int            n  = 0;
    bool           ok = saida.good() && ctx && EVP_DecryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1 &&
              EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, int(TAM_NONCE), nullptr) == 1 &&
              EVP_DecryptInit_ex(ctx.get(), nullptr, nullptr, k.data(), nonce) == 1 &&
              EVP_DecryptUpdate(ctx.get(), nullptr, &n, reinterpret_cast<const unsigned char*>(aad.data()), int(aad.size())) == 1;
    std::vector<unsigned char> in(BLOCO), out(BLOCO + 32);
    while (ok && resta > 0) {
        const std::streamsize pedir = std::streamsize(std::min<std::streamoff>(resta, std::streamoff(in.size())));
        ok = bool(f.read(reinterpret_cast<char*>(in.data()), pedir));
        ok = ok && EVP_DecryptUpdate(ctx.get(), out.data(), &n, in.data(), int(pedir)) == 1;
        if (ok)
            saida.write(reinterpret_cast<const char*>(out.data()), n);
        resta -= pedir;
    }
    // A tag confere tudo no fim: se não bate (arquivo mexido ou de outra chave), o temporário vai embora.
    ok = ok && EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_TAG, int(TAM_TAG), tag) == 1 &&
         EVP_DecryptFinal_ex(ctx.get(), out.data(), &n) == 1;
    if (ok)
        saida.write(reinterpret_cast<const char*>(out.data()), n);
    saida.close();
    if (!ok || !saida.good()) {
        BOOST_LOG_TRIVIAL(error) << "Filuna protegido: não decifrou " << arquivo.string();
        fs::remove(tmp, ec);
        erro = danificado;
        return {};
    }
    return tmp;
}

std::string miniatura(const fs::path& arquivo)
{
    fs::ifstream f(arquivo, std::ios::binary);
    json         cabecalho;
    std::string  aad;
    if (!ler_cabecalho(f, cabecalho, aad))
        return std::string();
    const std::string b64 = cabecalho.value("miniatura", std::string());
    if (b64.empty())
        return std::string();
    const wxMemoryBuffer png = wxBase64Decode(b64.data(), b64.size());
    return std::string(static_cast<const char*>(png.GetData()), png.GetDataLen());
}

}}} // namespace Slic3r::GUI::FilunaProtegido
