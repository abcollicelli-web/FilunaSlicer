#pragma once
// Erros técnicos das impressoras em palavras simples (regra do Filuna: o cliente nunca vê o JSON do Klipper).
// Mantém o código entre parênteses no fim, para o suporte achar o caso.
#include <string>

#include <nlohmann/json.hpp>

namespace Slic3r { namespace Filuna {

// "{"code":"key60", "msg":"Internal error on command:SDCARD_PRINT_FILE", ...}" (Creality K1/K2 pelo Moonraker)
inline std::string erro_simples(const std::string& bruto)
{
    if (bruto.empty())
        return bruto;
    std::string codigo, msg = bruto;
    const auto ini = bruto.find('{');
    if (ini != std::string::npos) {
        const nlohmann::json j = nlohmann::json::parse(bruto.substr(ini, bruto.rfind('}') + 1 - ini), nullptr, false);
        if (j.is_object()) {
            if (j.contains("code") && j["code"].is_string())
                codigo = j["code"].get<std::string>();
            if (j.contains("msg") && j["msg"].is_string())
                msg = j["msg"].get<std::string>();
        }
    }
    if (codigo.empty()) { // JSON dentro de outro texto (ex.: "HTTP 400: {'error': ..., 'message': '{"code":"key60"...}'}")
        const auto c = bruto.find("\"code\":\"");
        if (c != std::string::npos) {
            const auto fim = bruto.find('"', c + 8);
            if (fim != std::string::npos)
                codigo = bruto.substr(c + 8, fim - c - 8);
        }
    }
    const auto tem = [&](const char* t) { return bruto.find(t) != std::string::npos; };
    if (tem("SDCARD_PRINT_FILE"))
        return "A impressora recebeu o arquivo, mas recusou começar a imprimir. Confira se há alguma mensagem na tela dela "
               "(fim de impressão, retirar a peça ou a caixa de filamento) e tente de novo." +
               std::string(codigo.empty() ? "" : " (código " + codigo + ")");
    if (ini == std::string::npos)
        return bruto; // já é texto da impressora, sem JSON
    return "A impressora informou: " + msg + (codigo.empty() ? std::string() : " (código " + codigo + ")");
}

}} // namespace Slic3r::Filuna
