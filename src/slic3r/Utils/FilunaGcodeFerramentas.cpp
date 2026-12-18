#include "FilunaGcodeFerramentas.hpp"

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <boost/nowide/fstream.hpp>

namespace Slic3r {
namespace Filuna {

std::string trocar_ferramenta_na_linha(const std::string& linha, const std::map<int, int>& mapa)
{
    // forma aceita: T<dígitos> seguido de nada, espaços, comentário ";..." ou "\r"
    if (linha.size() < 2 || linha[0] != 'T' || !std::isdigit(static_cast<unsigned char>(linha[1])))
        return linha;
    std::size_t fim = 1;
    while (fim < linha.size() && std::isdigit(static_cast<unsigned char>(linha[fim])))
        ++fim;
    const std::string resto = linha.substr(fim);
    for (char c : resto) {
        if (c == ';')
            break;
        if (c != ' ' && c != '\t' && c != '\r')
            return linha; // "T1000X..." ou outra coisa: não é troca de ferramenta
    }
    const int  n  = std::atoi(linha.substr(1, fim - 1).c_str());
    const auto it = mapa.find(n);
    if (it == mapa.end() || it->second == n || it->second < 0)
        return linha;
    return "T" + std::to_string(it->second) + resto;
}

static std::string so_rgb(std::string c)
{
    if (!c.empty() && c[0] == '#')
        c.erase(0, 1);
    return c.size() >= 6 ? c.substr(0, 6) : std::string("FFFFFF");
}

static std::string json_texto(const std::string& s)
{
    std::string r = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\')
            r += '\\';
        if (static_cast<unsigned char>(c) >= 0x20)
            r += c;
    }
    return r + "\"";
}

std::string linha_paint_info(const std::vector<PinturaEntrada>& pinturas)
{
    std::ostringstream o;
    o << "; paint_info = [";
    bool primeiro = true;
    std::map<int, bool> ja;
    for (const PinturaEntrada& p : pinturas) {
        if (p.entrada < 0 || ja[p.entrada])
            continue;
        ja[p.entrada] = true;
        const std::string c = so_rgb(p.cor);
        const long        v = std::strtol(c.c_str(), nullptr, 16);
        if (!primeiro)
            o << ",";
        primeiro = false;
        o << "{\"material_type\":" << json_texto(p.tipo.empty() ? "PLA" : p.tipo) << ",\"paint_color\":[" << ((v >> 16) & 255) << ","
          << ((v >> 8) & 255) << "," << (v & 255) << "],\"paint_index\":" << p.entrada << "}";
    }
    o << "]";
    return o.str();
}

bool remapear_ferramentas(const std::string& origem, const std::string& destino, const std::map<int, int>& mapa,
                          const std::vector<PinturaEntrada>& pinturas, std::string& erro, int* trocas)
{
    boost::nowide::ifstream in(origem, std::ios::binary);
    if (!in) {
        erro = "não abriu o G-code para trocar as entradas";
        return false;
    }
    boost::nowide::ofstream out(destino, std::ios::binary | std::ios::trunc);
    if (!out) {
        erro = "não criou o G-code com as entradas escolhidas";
        return false;
    }
    const std::string paint = linha_paint_info(pinturas);
    bool              no_cabecalho = false, paint_feito = false, primeira = true;
    int               n_trocas = 0;
    std::string       linha;
    while (std::getline(in, linha)) {
        const bool cr = !linha.empty() && linha.back() == '\r';
        const std::string nl = cr ? "\r\n" : "\n";
        std::string        sem = cr ? linha.substr(0, linha.size() - 1) : linha;
        if (primeira) {
            primeira = false;
            no_cabecalho = sem.rfind("; HEADER_BLOCK_START", 0) == 0;
            if (!no_cabecalho) { // G-code sem cabeçalho: o paint_info vai na primeira linha
                out << paint << nl;
                paint_feito = true;
            }
        }
        if (sem.rfind("; paint_info = ", 0) == 0) { // o Anycubic Slicer repete a linha no fim do arquivo: troca todas
            out << paint;
            if (!in.eof())
                out << nl;
            paint_feito = true;
            continue;
        }
        if (no_cabecalho && sem.rfind("; HEADER_BLOCK_END", 0) == 0) {
            if (!paint_feito)
                out << paint << nl;
            paint_feito  = true;
            no_cabecalho = false;
        }
        const std::string nova = trocar_ferramenta_na_linha(sem, mapa);
        if (nova != sem)
            ++n_trocas;
        out << nova;
        if (!in.eof())
            out << nl;
    }
    out.flush();
    if (!out) {
        erro = "falhou ao gravar o G-code com as entradas escolhidas";
        return false;
    }
    if (trocas != nullptr)
        *trocas = n_trocas;
    return true;
}

} // namespace Filuna
} // namespace Slic3r
