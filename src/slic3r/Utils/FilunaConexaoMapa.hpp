#pragma once

// Filuna 2.5.118 — Mapa de conexões (base do sistema híbrido).
// Dada uma impressora (IP), testa todas as portas e protocolos que a gente conhece e diz, para cada uma, se responde ou
// não. É de leitura: só tenta abrir/conversar, nunca manda a impressora fazer nada. É daqui que a ponte da câmera e o
// reparo de conexão vão beber: primeiro saber "o que chega e o que não chega", depois decidir o que resolve.

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace Slic3r { namespace Filuna {

// Uma porta/protocolo conhecido de impressora.
struct PortaConhecida
{
    unsigned short porta;    // porta TCP
    std::string    nome;     // nome legível (log/tela)
    std::string    tipo;     // "controle", "camera", "arquivo", "status", "ssh"
    std::string    caminho;  // caminho HTTP a testar; vazio = só abrir a porta TCP
    bool           http;     // true: faz GET e confere 200; false: só conecta
};

// Resultado do teste de uma porta.
struct ResultadoPorta
{
    PortaConhecida porta;
    bool           responde = false;
    std::string    detalhe;  // "aberta", "HTTP 200", "sem resposta", "recusada"...
};

// A tabela de tudo que a gente sabe testar (todas as marcas/protocolos).
const std::vector<PortaConhecida>& portas_conhecidas();

// Testa uma porta só (tempo curto). Não mexe na impressora.
ResultadoPorta testar_porta(const std::string& ip, const PortaConhecida& p, int timeout_ms = 1500);

// Testa um IP contra a tabela toda.
std::vector<ResultadoPorta> mapear(const std::string& ip, int timeout_ms = 1500);

// O mesmo, em JSON para a tela/diagnóstico:
// { "ip", "em", "portas":[{porta,nome,tipo,responde,detalhe}], "resumo":{"chega":[nomes], "nao_chega":[nomes]} }
nlohmann::json mapear_json(const std::string& ip, int timeout_ms = 1500);

}} // namespace Slic3r::Filuna
