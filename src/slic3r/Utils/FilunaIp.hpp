#pragma once

// Filuna — conserta o IP que o cliente digitou antes de conferir.
// Casos reais: "192168100114" (sem pontos, beta 164), "10.0.0.43." (ponto no fim), "192,168,0,50", espaços.
// Sem pontos: usa as redes deste computador ("192.168.100.") para saber onde vão os pontos; com 12 dígitos e nenhuma
// rede que bata, separa de 3 em 3. Se não der para ter certeza, devolve como veio (a conferência normal recusa).

#include <string>
#include <vector>

namespace Slic3r { namespace Filuna {

inline bool octeto_ok(const std::string& s)
{
    if (s.empty() || s.size() > 3 || (s.size() > 1 && s[0] == '0'))
        return false;
    for (char c : s)
        if (c < '0' || c > '9')
            return false;
    return std::stoi(s) <= 255;
}

inline std::string ip_arrumado(const std::string& digitado, const std::vector<std::string>& redes)
{
    std::string ip;
    for (char c : digitado) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
            continue;
        ip += (c == ',' || c == ';') ? '.' : c;
    }
    while (!ip.empty() && ip.back() == '.')
        ip.pop_back();
    while (!ip.empty() && ip.front() == '.')
        ip.erase(ip.begin());
    if (ip.empty() || ip.find_first_not_of("0123456789") != std::string::npos)
        return ip;
    for (const std::string& rede : redes) {  // "192.168.100." -> "192168100"
        std::string so;
        for (char c : rede)
            if (c != '.')
                so += c;
        if (!so.empty() && ip.size() > so.size() && ip.compare(0, so.size(), so) == 0 && octeto_ok(ip.substr(so.size())))
            return rede + ip.substr(so.size());
    }
    if (ip.size() == 12) {
        const std::string a = ip.substr(0, 3), b = ip.substr(3, 3), c = ip.substr(6, 3), d = ip.substr(9, 3);
        if (octeto_ok(a) && octeto_ok(b) && octeto_ok(c) && octeto_ok(d))
            return a + "." + b + "." + c + "." + d;
    }
    return ip;
}

}} // namespace Slic3r::Filuna
