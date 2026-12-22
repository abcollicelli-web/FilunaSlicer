#include "FilunaCameraIAModelo.hpp"

#include "FilunaRecursos.hpp"
#include "libslic3r/Semver.hpp"

#include <boost/log/trivial.hpp>

namespace Slic3r { namespace Filuna { namespace CameraIAModelo {

using nlohmann::json;

bool valido(const json& m)
{
    if (!m.is_object() || m.value("tipo", std::string()) != TIPO || !Semver::parse(m.value("versao", std::string())))
        return false;
    const json& c = m.contains("classes") ? m["classes"] : json();
    const json& w = m.contains("pesos") ? m["pesos"] : json();
    const json& b = m.contains("vies") ? m["vies"] : json();
    const int   n = m.value("dimensao", 0);
    if (!c.is_array() || c.size() < 2 || !w.is_array() || w.size() != c.size() || !b.is_array() || b.size() != c.size() || n <= 0)
        return false;
    for (const json& linha : w)
        if (!linha.is_array() || int(linha.size()) != n)
            return false;
    for (const char* k : {"media", "desvio"})
        if (!m.contains(k) || !m[k].is_array() || int(m[k].size()) != n)
            return false;
    return c[0] == "ok";
}

json conferir(const std::string& texto, const std::string& chave_hex)
{
    const json pacote = json::parse(texto, nullptr, false);
    if (!pacote.is_object() || !pacote.contains("documento") || !pacote["documento"].is_string() || !pacote.contains("assinatura") ||
        !pacote["assinatura"].is_string())
        return json();
    const std::string doc = pacote["documento"].get<std::string>();
    if (!Recursos::verificar_ed25519(doc, pacote["assinatura"].get<std::string>(), chave_hex)) {
        BOOST_LOG_TRIVIAL(warning) << "Filuna IA da câmera: modelo com assinatura inválida, ignorado";
        return json();
    }
    json m = json::parse(doc, nullptr, false);
    return valido(m) ? m : json();
}

bool mais_novo(const json& a, const json& b)
{
    if (a.is_null())
        return false;
    if (b.is_null())
        return true;
    const auto va = Semver::parse(a.value("versao", std::string())), vb = Semver::parse(b.value("versao", std::string()));
    return va && (!vb || *va > *vb);
}

json escolher(const std::string& texto_programa, const std::string& texto_servidor, const std::string& chave_hex)
{
    json emb = texto_programa.empty() ? json() : conferir(texto_programa, chave_hex);
    json srv = texto_servidor.empty() ? json() : conferir(texto_servidor, chave_hex);
    if (!emb.is_null())
        emb["origem"] = "programa";
    if (mais_novo(srv, emb)) {
        srv["origem"] = "servidor";
        return srv;
    }
    return emb;
}

}}} // namespace Slic3r::Filuna::CameraIAModelo
