// Filuna CAM - conexão com a máquina: cabo USB (porta serial), Wi-Fi (TCP) ou máquina virtual.
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#pragma once
#include <memory>
#include <string>

namespace filuna::cam {

class MaquinaVirtual;

// Um caminho de ida e volta de bytes até a máquina.
class Transporte {
public:
    virtual ~Transporte() = default;
    virtual void escrever(const std::string &bytes) = 0;
    // Espera até `espera_s` segundos por resposta e devolve o que chegou (pode vir vazio).
    virtual std::string ler(double espera_s) = 0;
    // Relógio do transporte (real ou simulado), em segundos.
    virtual double agora_s() const = 0;
    virtual std::string descricao() const = 0;
};

// Abre a conexão descrita em texto:
//   "usb:/dev/ttyUSB0"  "usb:COM3"  "usb:/dev/ttyUSB0@115200"
//   "wifi:192.168.4.1"  "wifi:192.168.4.1:23"
// Lança CamError se não conseguir.
std::unique_ptr<Transporte> abrir_conexao(const std::string &alvo, int baud_padrao = 115200, int porta_padrao = 23);

// Máquina virtual dentro do próprio programa, com relógio simulado (não espera de verdade).
// `baud` simula o tempo que os bytes levam no cabo; 0 = instantâneo.
std::unique_ptr<Transporte> conexao_virtual(MaquinaVirtual &m, int baud = 115200);

} // namespace filuna::cam
