#pragma once

// Filuna 2.5.122 (item 26): teste da câmera na autoverificação.
//
// Antes o teste só aceitava uma foto JPEG em endereços fixos, e dizia "falhou" com a câmera funcionando: a Kobra X
// entrega vídeo FLV num endereço que muda a cada conexão, e a AD5X entrega vídeo MJPEG, que nunca termina. Agora o teste
// começa pelo endereço que o programa já conhece (o mesmo que a tela toca) e aceita FLV, MJPEG ou foto.
//
// Aqui fica só a regra, sem rede e sem tela, para poder ser testada. Quem fala com a câmera entra por `Testar`.

#include <algorithm>
#include <cstddef>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace Slic3r { namespace Filuna { namespace CameraTeste {

struct Endereco
{
    std::string url;
    bool        guardar{false};   // pode ir para a configuração guardada na conta
    bool        conhecido{false}; // veio da impressora (não é um palpite)
};

struct Resultado
{
    std::string estado;     // "ok", "atencao", "falha", "pulado" ou "interrompido" (os da autoverificação)
    std::string detalhe;    // sem endereço de rede nem código de vídeo: vai para o relatório
    std::string camera_url; // só quando pode ser guardado
    std::string tipo;       // "flv", "mjpeg" ou "jpeg"
    int         tentativas{0};
};

// Endereço com código de sessão, chave ou senha: serve só para agora e não pode ser guardado.
inline bool tem_codigo(const std::string& url)
{
    if (url.find("/live/") != std::string::npos)
        return true;
    const std::size_t ini   = url.find("://");
    const std::size_t maq   = ini == std::string::npos ? 0 : ini + 3;
    const std::size_t barra = url.find('/', maq);
    if (url.substr(maq, barra == std::string::npos ? std::string::npos : barra - maq).find('@') != std::string::npos)
        return true;
    for (const char* k : {"token=", "sign=", "s=", "key=", "pwd=", "password=", "auth="})
        for (std::size_t p = url.find(k); p != std::string::npos; p = url.find(k, p + 1))
            if (p > 0 && (url[p - 1] == '?' || url[p - 1] == '&'))
                return true;
    return false;
}

// Do mais provável ao menos: o que a tela da impressora já toca, o que o agente da marca informou (o vídeo e a foto do
// mesmo endereço) e, por último, os caminhos comuns do Klipper e da Creality.
inline std::vector<Endereco> enderecos(const std::string& do_cartao, const std::string& do_agente, const std::string& ip)
{
    std::vector<Endereco> v;
    auto por = [&v](const std::string& u, bool guardar, bool conhecido) {
        if (u.compare(0, 7, "http://") != 0 && u.compare(0, 8, "https://") != 0)
            return; // "bambu-lan", "webrtc://": não se abre por aqui
        if (std::any_of(v.begin(), v.end(), [&u](const Endereco& e) { return e.url == u; }))
            return;
        v.push_back({u, guardar && !tem_codigo(u), conhecido});
    };
    auto foto = [](std::string u) {
        const std::size_t p = u.find("action=stream");
        return p == std::string::npos ? std::string() : u.replace(p, 13, "action=snapshot");
    };
    por(do_agente == do_cartao ? std::string() : do_cartao, false, true); // o cartão já sabe este: não precisa guardar
    por(do_agente, true, true);
    por(foto(do_agente), true, true);
    por(foto(do_cartao), false, true);
    if (!ip.empty())
        for (const char* c : {"/webcam/?action=snapshot", ":8080/?action=snapshot", ":4408/webcam/?action=snapshot", "/webcam/snapshot",
                              ":8080/snapshot"})
            por("http://" + ip + c, true, false);
    return v;
}

// Testa um endereço: true com o tipo do que veio ("flv", "mjpeg", "jpeg"); false com o motivo em palavras.
using Testar = std::function<bool(const std::string& url, std::string& tipo, std::string& motivo)>;

// tem_camera: a impressora diz que tem câmera. tipo_verificado: o programa já confirmou o vídeo nesta conexão.
// acessorio: marca em que a câmera é vendida à parte.
inline Resultado avaliar(const std::vector<Endereco>& lista, const Testar& testar, const std::function<bool()>& parar, bool tem_camera,
                         const std::string& tipo_verificado, bool acessorio)
{
    Resultado   r;
    std::string motivo_conhecido;
    bool        havia_conhecido = false;
    for (const Endereco& e : lista) {
        if (parar && parar()) {
            r.estado = "interrompido";
            return r;
        }
        ++r.tentativas;
        std::string tipo, motivo;
        if (testar(e.url, tipo, motivo)) {
            r.estado  = "ok";
            r.tipo    = tipo;
            r.detalhe = tipo == "jpeg" ? "a câmera mandou uma foto" : "a câmera está mandando vídeo (" + tipo + ")";
            if (e.guardar)
                r.camera_url = e.url;
            return r;
        }
        if (e.conhecido) {
            if (!havia_conhecido)
                motivo_conhecido = motivo;
            havia_conhecido = true;
        }
    }
    const std::string n = std::to_string(r.tentativas) + " endereços tentados";
    if (!tipo_verificado.empty()) {
        r.estado  = "atencao";
        r.tipo    = tipo_verificado;
        r.detalhe = "a câmera já funcionou nesta conexão, mas não respondeu agora; outro aparelho pode estar usando o vídeo (" + n + ")";
    } else if (havia_conhecido && tem_camera) {
        r.estado  = "falha";
        r.detalhe = "a câmera que a impressora informou não respondeu" + (motivo_conhecido.empty() ? std::string() : ": " + motivo_conhecido) +
                    " (" + n + ")";
    } else if (r.tentativas == 0) {
        r.estado  = "pulado";
        r.detalhe = "câmera não testada: sem endereço de rede para procurar";
    } else if (acessorio) {
        r.estado  = "pulado";
        r.detalhe = "nenhuma câmera respondeu: nesta marca a câmera pode ser um acessório à parte (" + n + ")";
    } else if (tem_camera) {
        r.estado  = "pulado";
        r.detalhe = "câmera não testada: a impressora diz que tem câmera, mas não informa o endereço (" + n + ")";
    } else {
        r.estado  = "pulado";
        r.detalhe = "nenhuma câmera respondeu; talvez a impressora não tenha (" + n + ")";
    }
    return r;
}

}}} // namespace Slic3r::Filuna::CameraTeste
