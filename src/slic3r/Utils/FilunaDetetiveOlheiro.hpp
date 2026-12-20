#pragma once

// Filuna — Detetive (2.5.118), o OLHEIRO: a parte que olha a rede. Só lê.
//
// Recebe um Retrato pronto da impressora (endereço, agente, se está conectada, se está imprimindo, se o cartão já tem
// câmera) e devolve o que achou em cada porta da tabela (FilunaDetetiveTabela.hpp). Não consulta nada do programa: roda
// fora da linha da tela e também num programa de teste.
//
// O que ele faz, e só isso:
//   - abre UMA porta por vez no endereço (até 1,2 s cada; endereço sem ninguém = 15 portas x 1,2 s = 18 s), só as
//     portas da tabela;
//   - nas portas abertas, um GET de leitura quando a tabela manda: /printer/info (Moonraker), /api/version (página),
//     /call/webrtc_local (câmera WebRTC da Creality) e uma foto "?action=snapshot" (câmera MJPEG, só em agente Moonraker);
//   - a resposta serve só para classificar e é jogada fora.
// O que ele NUNCA faz: mandar comando, aquecer, mover, mandar código de acesso, abrir vídeo contínuo (?action=stream,
// /flv), listar arquivos, tocar nas portas 6000, 322 e 990 da Bambu, ler o certificado da 8883.
// Impressora imprimindo ou com estado desconhecido: não olha nada (portas_a_olhar devolve vazio).

#include <atomic>
#include <chrono>
#include <string>
#include <vector>

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/address_v4.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/steady_timer.hpp>

#include "FilunaCameraWebrtc.hpp"
#include "FilunaDetetiveTabela.hpp"

namespace Slic3r { namespace Filuna { namespace Detetive {

// A porta aceita conexão? Igual a Filuna::portas_abertas({ip}, porta, espera) (FilunaRede.hpp), só que para UM endereço
// e sem esperar o prazo inteiro quando a resposta (aceitou ou recusou) chega antes: com 15 portas, uma impressora ligada
// é olhada em poucos segundos em vez de 18.
inline bool porta_aberta(const std::string& ip, unsigned short porta, std::chrono::milliseconds espera)
{
    namespace net = boost::asio;
    boost::system::error_code ec;
    const auto                addr = net::ip::make_address_v4(ip, ec);
    if (ec)
        return false;
    net::io_context      io;
    net::ip::tcp::socket s(io);
    net::steady_timer    t(io, espera);
    bool                 abriu = false;
    s.async_connect({addr, porta}, [&abriu, &t](const boost::system::error_code& e) {
        abriu = !e;
        t.cancel();
    });
    t.async_wait([&s](const boost::system::error_code& e) {
        if (!e) { // o prazo venceu: desiste da conexão
            boost::system::error_code ig;
            s.close(ig);
        }
    });
    io.run();
    boost::system::error_code ig;
    s.close(ig);
    return abriu;
}

// Olha as portas permitidas para este retrato. `parar` (opcional) interrompe entre uma porta e outra.
inline std::vector<Achado> olhar(const Retrato& r, const std::atomic<bool>* parar = nullptr)
{
    std::vector<Achado>       achados;
    boost::system::error_code ec;
    boost::asio::ip::make_address_v4(r.ip, ec); // só endereço IPv4 escrito em números (nunca nome, nunca IPv6)
    if (ec)
        return achados;
    for (const unsigned short porta : portas_a_olhar(r)) {
        if (parar != nullptr && parar->load())
            break;
        Achado a;
        a.porta  = porta;
        a.aberta = porta_aberta(r.ip, porta, std::chrono::milliseconds(1200));
        if (a.aberta) {
            const Assinatura* s     = sonda_da_porta(porta, r);
            const std::string sonda = s != nullptr ? s->sonda : "abre";
            if (sonda == "moonraker-info" || sonda == "http-get" || sonda == "mjpeg-foto") {
                // identificação: conexão em até 2 s, tudo em até 3 s. A foto da câmera pode ter alguns MB.
                LeituraHttp l;
                a.sondada = true;
                if (http_ler(r.ip, porta, s->caminho, std::chrono::milliseconds(2000), std::chrono::milliseconds(3000), l,
                             sonda == "mjpeg-foto" ? 4u * 1024u * 1024u : 64u * 1024u)) {
                    a.status    = int(l.status);
                    a.tamanho   = l.tamanho;
                    a.corpo     = l.corpo;
                    a.cabecalho = l.cabecalho;
                }
            } else if (sonda == "creality-webrtc") {
                a.sondada = true;
                if (creality_webrtc_responde(r.ip)) {
                    a.status  = 200;
                    a.corpo   = "{";
                    a.tamanho = 1;
                }
            }
        }
        achados.push_back(a);
    }
    return achados;
}

// Investigação inteira: olha e classifica. O que a rede respondeu morre aqui; sai só o mapa (lista branca).
inline nlohmann::json investigar(const Retrato& r, const std::atomic<bool>* parar = nullptr)
{
    return mapa_json(classificar(olhar(r, parar), r));
}

// A câmera MJPEG achada respondeu com uma foto de verdade? (o mapa diz: serviço "mjpeg" aberto e provado sem código)
inline bool mapa_tem_camera_provada(const nlohmann::json& mapa, const std::string& servico)
{
    const nlohmann::json m = limpar(mapa);
    for (const auto& s : m["servicos"])
        if (s["servico"].get<std::string>() == servico && s["funcao"].get<std::string>() == "camera" && s["aberta"].get<bool>() &&
            s["sem_codigo_ok"].get<bool>())
            return true;
    return false;
}

}}} // namespace Slic3r::Filuna::Detetive
