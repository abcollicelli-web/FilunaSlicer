// Filuna CAM - conexão com a máquina: cabo USB (porta serial), Wi-Fi (TCP) ou máquina virtual.
// Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#include "conexao.hpp"
#include "maquina_virtual.hpp"
#include "profiles.hpp"

#include <chrono>
#include <cstring>
#include <thread>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace filuna::cam {

namespace {

double relogio()
{
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

// ---------------------------------------------------------------- máquina virtual
class TransporteVirtual : public Transporte {
public:
    TransporteVirtual(MaquinaVirtual &m, int baud) : m_(m), baud_(baud) {}
    void escrever(const std::string &b) override
    {
        // Cada byte leva 10 bits no cabo serial.
        if (baud_ > 0) m_.avancar(double(b.size()) * 10.0 / baud_);
        m_.receber(b);
        pendente_ += m_.respostas();
    }
    std::string ler(double espera) override
    {
        const double passo = 0.001;
        double feito = 0;
        while (pendente_.empty() && feito < espera) {
            double d = std::min(passo, espera - feito);
            m_.avancar(d);
            feito += d;
            pendente_ += m_.respostas();
        }
        std::string r;
        r.swap(pendente_);
        return r;
    }
    double agora_s() const override { return m_.tempo_s(); }
    std::string descricao() const override { return "máquina virtual (" + m_.config().dialeto + ")"; }

private:
    MaquinaVirtual &m_;
    int baud_;
    std::string pendente_;
};

#ifdef _WIN32
// ---------------------------------------------------------------- Windows (não testado ainda)
struct IniciaWinsock {
    IniciaWinsock() { WSADATA d; WSAStartup(MAKEWORD(2, 2), &d); }
};

class TransporteSerial : public Transporte {
public:
    TransporteSerial(const std::string &porta, int baud) : nome_(porta)
    {
        std::string caminho = porta.rfind("\\\\.\\", 0) == 0 ? porta : "\\\\.\\" + porta;
        h_ = CreateFileA(caminho.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h_ == INVALID_HANDLE_VALUE)
            throw CamError("conexao", "Não consegui abrir a porta " + porta + ". Confira o cabo e se outro programa está usando a porta.");
        DCB dcb{};
        dcb.DCBlength = sizeof dcb;
        GetCommState(h_, &dcb);
        dcb.BaudRate = baud;
        dcb.ByteSize = 8;
        dcb.Parity = NOPARITY;
        dcb.StopBits = ONESTOPBIT;
        dcb.fDtrControl = DTR_CONTROL_ENABLE;
        dcb.fRtsControl = RTS_CONTROL_ENABLE;
        dcb.fOutxCtsFlow = FALSE;
        dcb.fOutX = dcb.fInX = FALSE;
        SetCommState(h_, &dcb);
        COMMTIMEOUTS to{};
        to.ReadIntervalTimeout = MAXDWORD;
        SetCommTimeouts(h_, &to);
    }
    ~TransporteSerial() override { CloseHandle(h_); }
    void escrever(const std::string &b) override
    {
        DWORD n = 0;
        if (!WriteFile(h_, b.data(), DWORD(b.size()), &n, nullptr) || n != b.size())
            throw CamError("conexao", "A conexão com a máquina caiu (porta " + nome_ + ").");
    }
    std::string ler(double espera) override
    {
        double fim = relogio() + espera;
        std::string r;
        char buf[512];
        do {
            DWORD n = 0;
            if (!ReadFile(h_, buf, sizeof buf, &n, nullptr))
                throw CamError("conexao", "A conexão com a máquina caiu (porta " + nome_ + ").");
            if (n) { r.append(buf, n); break; }
            Sleep(2);
        } while (relogio() < fim);
        return r;
    }
    double agora_s() const override { return relogio(); }
    std::string descricao() const override { return "cabo USB (" + nome_ + ")"; }

private:
    HANDLE h_;
    std::string nome_;
};
using Soquete = SOCKET;
static void fechar_soquete(Soquete s) { closesocket(s); }
static bool soquete_ruim(Soquete s) { return s == INVALID_SOCKET; }
#else
// ---------------------------------------------------------------- Linux e macOS
speed_t velocidade(int baud)
{
    switch (baud) {
    case 9600: return B9600;
    case 19200: return B19200;
    case 38400: return B38400;
    case 57600: return B57600;
    case 115200: return B115200;
    case 230400: return B230400;
#ifdef B250000
    case 250000: return B250000;
#endif
#ifdef B460800
    case 460800: return B460800;
#endif
#ifdef B921600
    case 921600: return B921600;
#endif
    default: throw CamError("conexao", "Velocidade de porta não suportada: " + std::to_string(baud) + ".");
    }
}

class TransporteSerial : public Transporte {
public:
    TransporteSerial(const std::string &porta, int baud) : nome_(porta)
    {
        fd_ = ::open(porta.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK);
        if (fd_ < 0)
            throw CamError("conexao", "Não consegui abrir a porta " + porta + " (" + std::strerror(errno) +
                                          "). Confira o cabo e se outro programa está usando a porta.");
        termios t{};
        if (tcgetattr(fd_, &t) == 0) {
            cfmakeraw(&t);
            speed_t v = velocidade(baud);
            cfsetispeed(&t, v);
            cfsetospeed(&t, v);
            t.c_cflag |= CLOCAL | CREAD;
            t.c_cflag &= ~(CSTOPB | PARENB | CRTSCTS);
            t.c_cc[VMIN] = 0;
            t.c_cc[VTIME] = 0;
            tcsetattr(fd_, TCSANOW, &t);
            tcflush(fd_, TCIOFLUSH);
        } // Se não for uma porta de verdade (pseudoterminal de teste), segue assim mesmo.
    }
    ~TransporteSerial() override { ::close(fd_); }
    void escrever(const std::string &b) override
    {
        size_t feito = 0;
        double limite = relogio() + 5;
        while (feito < b.size()) {
            ssize_t n = ::write(fd_, b.data() + feito, b.size() - feito);
            if (n > 0) { feito += size_t(n); continue; }
            if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
                throw CamError("conexao", "A conexão com a máquina caiu (porta " + nome_ + ").");
            if (relogio() > limite) throw CamError("conexao", "A máquina parou de receber dados (porta " + nome_ + ").");
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    std::string ler(double espera) override
    {
        fd_set fs;
        FD_ZERO(&fs);
        FD_SET(fd_, &fs);
        timeval tv{long(espera), long((espera - long(espera)) * 1e6)};
        std::string r;
        if (::select(fd_ + 1, &fs, nullptr, nullptr, &tv) > 0) {
            char buf[1024];
            ssize_t n;
            while ((n = ::read(fd_, buf, sizeof buf)) > 0) r.append(buf, size_t(n));
            if (n == 0 && r.empty()) throw CamError("conexao", "A conexão com a máquina caiu (porta " + nome_ + ").");
            if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR && r.empty())
                throw CamError("conexao", "A conexão com a máquina caiu (porta " + nome_ + ").");
        }
        return r;
    }
    double agora_s() const override { return relogio(); }
    std::string descricao() const override { return "cabo USB (" + nome_ + ")"; }

private:
    int fd_ = -1;
    std::string nome_;
};
using Soquete = int;
static void fechar_soquete(Soquete s) { ::close(s); }
static bool soquete_ruim(Soquete s) { return s < 0; }
#endif

// ---------------------------------------------------------------- Wi-Fi (TCP, porta 23 = "telnet" das máquinas)
class TransporteTcp : public Transporte {
public:
    TransporteTcp(const std::string &host, int porta) : nome_(host + ":" + std::to_string(porta))
    {
#ifdef _WIN32
        static IniciaWinsock ws;
#endif
        addrinfo dica{}, *res = nullptr;
        dica.ai_family = AF_UNSPEC;
        dica.ai_socktype = SOCK_STREAM;
        if (getaddrinfo(host.c_str(), std::to_string(porta).c_str(), &dica, &res) != 0 || !res)
            throw CamError("conexao", "Não achei a máquina " + host + " na rede.");
        s_ = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
        bool ok = !soquete_ruim(s_) && ::connect(s_, res->ai_addr, (int)res->ai_addrlen) == 0;
        freeaddrinfo(res);
        if (!ok) {
            if (!soquete_ruim(s_)) fechar_soquete(s_);
            throw CamError("conexao", "Não consegui conectar na máquina " + nome_ +
                                          ". Confira se ela está ligada e na mesma rede Wi-Fi do computador.");
        }
        int um = 1;
        setsockopt(s_, IPPROTO_TCP, TCP_NODELAY, (const char *)&um, sizeof um);
    }
    ~TransporteTcp() override { fechar_soquete(s_); }
    void escrever(const std::string &b) override
    {
        size_t feito = 0;
        while (feito < b.size()) {
            int n = (int)::send(s_, b.data() + feito, (int)(b.size() - feito), 0);
            if (n <= 0) throw CamError("conexao", "A conexão Wi-Fi com a máquina caiu (" + nome_ + ").");
            feito += size_t(n);
        }
    }
    std::string ler(double espera) override
    {
        fd_set fs;
        FD_ZERO(&fs);
        FD_SET(s_, &fs);
        timeval tv{long(espera), long((espera - long(espera)) * 1e6)};
        std::string r;
        if (::select((int)s_ + 1, &fs, nullptr, nullptr, &tv) > 0) {
            char buf[2048];
            int n = (int)::recv(s_, buf, sizeof buf, 0);
            if (n <= 0) throw CamError("conexao", "A máquina fechou a conexão Wi-Fi (" + nome_ + ").");
            r.append(buf, size_t(n));
        }
        return r;
    }
    double agora_s() const override { return relogio(); }
    std::string descricao() const override { return "Wi-Fi (" + nome_ + ")"; }

private:
    Soquete s_;
    std::string nome_;
};

} // namespace

std::unique_ptr<Transporte> abrir_conexao(const std::string &alvo, int baud_padrao, int porta_padrao)
{
    auto dp = alvo.find(':');
    if (dp == std::string::npos)
        throw CamError("conexao", "Conexão inválida: use usb:PORTA ou wifi:IP.");
    std::string tipo = alvo.substr(0, dp), resto = alvo.substr(dp + 1);
    if (tipo == "usb" || tipo == "serial") {
        int baud = baud_padrao;
        auto a = resto.find('@');
        if (a != std::string::npos) { baud = std::stoi(resto.substr(a + 1)); resto = resto.substr(0, a); }
        return std::make_unique<TransporteSerial>(resto, baud);
    }
    if (tipo == "wifi" || tipo == "tcp") {
        int porta = porta_padrao;
        auto c = resto.rfind(':');
        if (c != std::string::npos) { porta = std::stoi(resto.substr(c + 1)); resto = resto.substr(0, c); }
        return std::make_unique<TransporteTcp>(resto, porta);
    }
    throw CamError("conexao", "Tipo de conexão desconhecido: " + tipo + ". Use usb ou wifi.");
}

std::unique_ptr<Transporte> conexao_virtual(MaquinaVirtual &m, int baud) { return std::make_unique<TransporteVirtual>(m, baud); }

} // namespace filuna::cam
