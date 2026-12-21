#pragma once

// Filuna — filtro único do que SAI DO COMPUTADOR para o site (plano FILUNA/MOTOR-ORCA-SEGUNDO-PLANO.md, E1b e seção 13.7).
// Sem wx, sem rede. Testes: tests/slic3rutils/test_filuna_tela.cpp, tag [FilunaParaOSite].
//
// para_o_site(json): Raio X, Autoverificação, diagnóstico do programa e Detetive. Tira endereço (IP, MAC), código de
// acesso, chaves, endereço de câmera e número de série; em todo texto que sobra, mascara token de vídeo
// (/live/<x>, token=, s=, sign=), o endereço de http(s)/rtsp(s)/mqtts, IP solto e MAC. Mantém "camera" (sim/não),
// "camera_tipo" e "dev_id" (o site acha a impressora por ele; ele já chega pela sincronização da conta).
//
// para_a_conta(json): só para o conexao_json da sincronização da conta. DECISÃO DO DONO (21/12/2026, seção 11): a
// sincronização CONTINUA levando IP, código de acesso e conexão (trocar de PC e tudo conecta sozinho). Só o token do
// vídeo da Kobra X (/live/<código>) não é guardado.
//
// Fora da chave motor_unico: vale sempre.

#include <cctype>
#include <set>
#include <string>

#include <nlohmann/json.hpp>

namespace Slic3r { namespace Filuna {

namespace para_o_site_detalhe {

inline bool corte(char c)
{
    return c == ' ' || c == '"' || c == '\'' || c == '?' || c == '&' || c == '#' || c == '/' || c == '\\' || c == '\r' || c == '\n' ||
           c == '\t' || c == '<' || c == '>' || c == ',' || c == ';' || c == '}' || c == ']' || c == ')' || c == '(' || c == '{' || c == '[';
}

inline bool digito(char c) { return c >= '0' && c <= '9'; }
inline bool hexa(char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; }

// IPv4 solto começando em p: quatro números de 0 a 255, sem zero à esquerda ("01.08.05.00" é versão de firmware, não IP)
inline std::size_t ipv4_em(const std::string& s, std::size_t p)
{
    if (p > 0 && (digito(s[p - 1]) || s[p - 1] == '.'))
        return 0;
    std::size_t i = p;
    for (int g = 0; g < 4; ++g) {
        const std::size_t ini = i;
        while (i < s.size() && digito(s[i]) && i - ini < 4)
            ++i;
        const std::size_t n = i - ini;
        if (n == 0 || n > 3 || (n > 1 && s[ini] == '0') || std::stoi(s.substr(ini, n)) > 255)
            return 0;
        if (g < 3) {
            if (i >= s.size() || s[i] != '.')
                return 0;
            ++i;
        }
    }
    if (i < s.size() && (digito(s[i]) || (s[i] == '.' && i + 1 < s.size() && digito(s[i + 1]))))
        return 0;
    return i - p;
}

// MAC: seis pares hexadecimais separados por ":" ou "-"
inline std::size_t mac_em(const std::string& s, std::size_t p)
{
    if (p > 0 && hexa(s[p - 1]))
        return 0;
    if (p + 17 > s.size())
        return 0;
    const char sep = s[p + 2];
    if (sep != ':' && sep != '-')
        return 0;
    for (int g = 0; g < 6; ++g) {
        const std::size_t i = p + g * 3;
        if (!hexa(s[i]) || !hexa(s[i + 1]))
            return 0;
        if (g < 5 && s[i + 2] != sep)
            return 0;
    }
    if (p + 17 < s.size() && hexa(s[p + 17]))
        return 0;
    return 17;
}

} // namespace para_o_site_detalhe

// Mascara um texto livre (mensagem, registro, nome "K2-48A7 (192.168.1.3)", endereço).
inline std::string mascarar_texto(const std::string& texto)
{
    using namespace para_o_site_detalhe;
    std::string r = texto;
    // 1) código do vídeo: /live/<token> -> /live/***
    for (std::size_t p = r.find("/live/"); p != std::string::npos; p = r.find("/live/", p + 1)) {
        const std::size_t ini = p + 6;
        std::size_t       fim = ini;
        while (fim < r.size() && !corte(r[fim]))
            ++fim;
        if (fim > ini && r.compare(ini, fim - ini, "***") != 0)
            r.replace(ini, fim - ini, "***");
    }
    // 2) valores de consulta que são chave: token=, s= (envio da Kobra X), sign=
    for (const char* k : {"token=", "s=", "sign="}) {
        const std::string chave = k;
        for (std::size_t p = r.find(chave); p != std::string::npos; p = r.find(chave, p + 1)) {
            if (p == 0 || (r[p - 1] != '?' && r[p - 1] != '&'))
                continue;
            const std::size_t ini = p + chave.size();
            std::size_t       fim = ini;
            while (fim < r.size() && !corte(r[fim]))
                ++fim;
            if (fim > ini && r.compare(ini, fim - ini, "***") != 0)
                r.replace(ini, fim - ini, "***");
        }
    }
    // 3) o endereço (IP ou nome) de qualquer http://, https://, rtsp://, rtsps://, mqtts:// -> <ip>
    for (const char* esq : {"http://", "https://", "rtsp://", "rtsps://", "mqtts://", "webrtc://"}) {
        const std::string e = esq;
        for (std::size_t p = r.find(e); p != std::string::npos; p = r.find(e, p + 1)) {
            std::size_t ini = p + e.size();
            // usuário:senha@ antes do endereço
            const std::size_t arroba = r.find('@', ini);
            std::size_t       fim0   = ini;
            while (fim0 < r.size() && !corte(r[fim0]))
                ++fim0;
            if (arroba != std::string::npos && arroba < fim0) {
                r.replace(ini, arroba - ini, "***");
                ini += 4; // "***@"
            }
            std::size_t fim = ini;
            while (fim < r.size() && r[fim] != ':' && !corte(r[fim]))
                ++fim;
            if (fim > ini && r.compare(ini, fim - ini, "<ip>") != 0 && r.compare(ini, fim - ini, "127.0.0.1") != 0 &&
                r.compare(ini, fim - ini, "localhost") != 0)
                r.replace(ini, fim - ini, "<ip>");
        }
    }
    // 4) IP solto e MAC
    for (std::size_t p = 0; p < r.size(); ++p) {
        if (digito(r[p])) {
            if (const std::size_t n = ipv4_em(r, p); n > 0) {
                if (r.compare(p, n, "127.0.0.1") != 0)
                    r.replace(p, n, "<ip>");
                p += 3;
                continue;
            }
        }
        if (hexa(r[p]))
            if (const std::size_t n = mac_em(r, p); n > 0) {
                r.replace(p, n, "<mac>");
                p += 4;
            }
    }
    return r;
}

// Chaves que nunca vão ao site (comparadas em minúsculas).
inline const std::set<std::string>& chaves_sensiveis()
{
    static const std::set<std::string> s = {
        "ip", "ip_addr", "ipaddr", "ip_address", "ipaddress", "dev_ip", "host", "print_host", "print_host_webui", "mac", "macaddr",
        "mac_address", "codigo", "codigo_acesso", "access_code", "checkcode", "password", "senha", "token", "api_key", "apikey",
        "chave_api", "camera_url", "camera_repasse", "camera_flv", "rtspurl", "rtsp_url", "flv_url", "stream_url",
        "camerastreamurl", "urls", "sn", "serial", "serialnumber", "serial_number", "mainboardid", "mainboard_id",
        "flashregistercode", "polarregistercode", "location", "fileuploadurl"};
    return s;
}

inline nlohmann::json para_o_site(const nlohmann::json& j)
{
    if (j.is_object()) {
        nlohmann::json r = nlohmann::json::object();
        for (auto it = j.begin(); it != j.end(); ++it) {
            std::string k = it.key();
            for (auto& c : k)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (chaves_sensiveis().count(k))
                continue;
            r[it.key()] = para_o_site(it.value());
        }
        return r;
    }
    if (j.is_array()) {
        nlohmann::json r = nlohmann::json::array();
        for (const auto& x : j)
            r.push_back(para_o_site(x));
        return r;
    }
    if (j.is_string())
        return mascarar_texto(j.get<std::string>());
    return j;
}

// Sincronização da conta: tudo continua (IP, código, conexão), menos texto com o token do vídeo da Kobra X.
inline nlohmann::json para_a_conta(const nlohmann::json& j)
{
    if (j.is_object()) {
        nlohmann::json r = nlohmann::json::object();
        for (auto it = j.begin(); it != j.end(); ++it) {
            if (it.value().is_string() && it.value().get<std::string>().find("/live/") != std::string::npos)
                continue;
            r[it.key()] = para_a_conta(it.value());
        }
        return r;
    }
    if (j.is_array()) {
        nlohmann::json r = nlohmann::json::array();
        for (const auto& x : j)
            if (!(x.is_string() && x.get<std::string>().find("/live/") != std::string::npos))
                r.push_back(para_a_conta(x));
        return r;
    }
    return j;
}

}} // namespace Slic3r::Filuna
