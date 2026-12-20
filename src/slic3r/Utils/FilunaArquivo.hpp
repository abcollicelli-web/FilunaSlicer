#pragma once
// Leitura de arquivos com acento no nome ou na pasta (ex.: "Eucarístico.gcode", "C:\Users\José\...").
// No Windows o programa guarda o caminho em UTF-8; o std::ifstream lê esse texto na página de código do Windows e não
// acha o arquivo. O boost::nowide converte o UTF-8 para o caminho largo do Windows. Se mesmo assim não abrir, tenta o
// jeito antigo (std::ifstream), para não quebrar quem já funcionava com o caminho na página de código local.
#include <fstream>
#include <istream>
#include <memory>
#include <string>

#include <boost/nowide/fstream.hpp>

namespace Slic3r { namespace Filuna {

inline std::unique_ptr<std::istream> abrir_leitura(const std::string& caminho)
{
    auto utf8 = std::make_unique<boost::nowide::ifstream>(caminho.c_str(), std::ios::binary);
    if (utf8->is_open())
        return utf8;
    return std::make_unique<std::ifstream>(caminho, std::ios::binary);
}

}} // namespace Slic3r::Filuna
