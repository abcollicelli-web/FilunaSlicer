#pragma once

// Identificação dos motores internos do Filuna (decisão do proprietário, 13/11/2026).
// O produto é um só — Filuna Slicer — mas cada motor tem nome e versão próprios, para que a
// atualização pelo servidor (guia-v1/03 §5, pacotes de recursos por id) possa evoluir um motor
// sem recompilar os outros e para que o suporte saiba exatamente o que o cliente está rodando.
// Regras:
// - a versão de um motor só muda junto com uma mudança real nele, registrada no
//   FILUNA/REGISTRO-CONTINUIDADE-ETAPAS.md;
// - ids são estáveis: são a chave dos pacotes de atualização e nunca mudam;
// - o esquema do banco local não vem daqui: é o PRAGMA user_version do FilunaDb.

#include <string>
#include <vector>

namespace Slic3r::Filuna {

// Versão da camada Filuna do produto (não é a versão do Orca que serve de base).
inline constexpr const char* VERSAO_FILUNA_SLICER = "1.3.0-beta";

struct Motor
{
    const char* id;     // chave do pacote de atualização (nunca muda)
    const char* nome;   // como aparece para o cliente
    const char* versao;
};

// Os motores internos e suas versões atuais.
inline const std::vector<Motor>& motores_filuna()
{
    static const std::vector<Motor> lista = {
        {"cad", "Filuna CAD", "1.1.0"},                   // aba Design: seleção, esboço, receita (base Orca + camada Filuna)
        {"dados", "Filuna Dados", "1.2.0"},               // banco local, fórmulas de estoque e leitor de G-code
        {"sincronizacao", "Filuna Sincronização", "1.0.0"}, // fila, enviar/receber e restauração
        {"telas", "Filuna Telas", "1.9.8"},               // 1.9.8 = painel do Detetive fora da tela do cliente (decisão do dono, 20/12/2026) e novidade da 2.5.118 corrigida; 1.9.7 = 2.5.118 (Detetive: "Conexões desta impressora"; regra 7); 1.9.6 = 2.5.109 (Projetos, portfólio, novidades; acima da 1.9.5 da 2.5.108, regra 7); 1.9.5 = 2.5.108 (acima da correção 1.9.4 já publicada; sem isso as páginas novas da 2.5.108 seriam trocadas pela correção); 1.9.2 = 2.5.107 (acima da 1.9.1; regra 7 da ATUALIZACAO-REMOTA); páginas web internas (Meu espaço, Estoque, Dispositivos, Farm, Modelos 3D, Assistente); 1.4 = geração com o Assistente; 1.5 = com o Post nas redes sociais (a correção 1.4 não cobre); 1.6 = Meu espaço em grupos, Raio X central e Estoque animado; 1.7 = Filuna Home com avisos personalizados, plugins e API; 1.8 = Assistência técnica unida ao Raio X (busca de código e conversa com a Filuna no Reparo); 1.9 = Raio X do equipamento (diagnóstico: leitura completa, testes guiados, saúde ao longo do tempo)
        {"inicio", "Filuna Início", "1.2.0"},             // tela Início (resources/web/homepage e o que ela usa de web/include); 1.1 = suporte por categoria e card de modelo dentro do Filuna (a correção 1.0 não cobre); 1.2 = aviso da Store pela versão do pacote
        {"atualizacao", "Filuna Atualização", "1.2.0"},   // catálogo assinado, download, SHA-256, modo Store e correção de telas por geração
    };
    return lista;
}

// Versão embutida de um motor ("" quando o id não existe).
inline std::string versao_embutida(const std::string& id)
{
    for (const Motor& m : motores_filuna())
        if (id == m.id)
            return m.versao;
    return {};
}

} // namespace Slic3r::Filuna
