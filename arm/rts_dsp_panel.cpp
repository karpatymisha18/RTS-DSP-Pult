#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include "rts_dsp_panel.hpp"

#include <imgui.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace openrts::arm {
namespace {

struct RtsDspState {
    std::array<char, 256> host{"127.0.0.1"};
    std::array<char, 8> port{"800"};
    std::array<char, 64> nick{"Dispatcher"};
    SOCKET socket = INVALID_SOCKET;
    bool connecting = false;
    bool connected = false;
    bool winsock = false;
    std::string status = "Не підключено";
    std::string log;
    std::vector<char> tx;
    std::size_t tx_offset = 0;
    std::array<unsigned char, 2> reply_prefix{};
    std::size_t reply_prefix_size = 0;
    bool reply_decoded = false;
};
RtsDspState state;

void log_line(const std::string& line) {
    state.log += line + "\n";
    if (state.log.size() > 24000) state.log.erase(0, state.log.size() - 16000);
}

void close_socket(const char* reason) {
    if (state.socket != INVALID_SOCKET) {
        shutdown(state.socket, SD_BOTH);
        closesocket(state.socket);
    }
    state.socket = INVALID_SOCKET;
    state.connecting = false;
    state.connected = false;
    state.tx.clear();
    state.tx_offset = 0;
    state.status = reason;
}

void put16(std::vector<char>& out, std::uint16_t value) {
    out.push_back(static_cast<char>(value & 0xff));
    out.push_back(static_cast<char>((value >> 8) & 0xff));
}
void put32(std::vector<char>& out, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>((value >> (i * 8)) & 0xff));
}

std::vector<char> initial_packet() {
    std::wstring nick;
    const int needed = MultiByteToWideChar(CP_UTF8, 0, state.nick.data(), -1, nullptr, 0);
    if (needed > 1) {
        nick.resize(static_cast<std::size_t>(needed));
        MultiByteToWideChar(CP_UTF8, 0, state.nick.data(), -1, nick.data(), needed);
        nick.resize(static_cast<std::size_t>(needed - 1));
    }
    if (nick.empty()) nick = L"Dispatcher";
    if (nick.size() > 15) nick.resize(15);

    std::vector<char> packet;
    packet.reserve(12 + nick.size() * 2);
    put16(packet, 0x4500);
    put32(packet, static_cast<std::uint32_t>(12 + nick.size() * 2));
    put16(packet, 101);
    put16(packet, static_cast<std::uint16_t>(nick.size()));
    for (wchar_t ch : nick) put16(packet, static_cast<std::uint16_t>(ch));
    put16(packet, 0);
    return packet;
}

void begin_connect() {
    if (!state.winsock) {
        WSADATA data{};
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
            state.status = "Помилка ініціалізації Winsock";
            return;
        }
        state.winsock = true;
    }

    ADDRINFOA hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    ADDRINFOA* addresses = nullptr;
    if (GetAddrInfoA(state.host.data(), state.port.data(), &hints, &addresses) != 0) {
        state.status = "Не вдалося знайти сервер";
        return;
    }

    SOCKET candidate = INVALID_SOCKET;
    for (auto* address = addresses; address; address = address->ai_next) {
        candidate = socket(address->ai_family, address->ai_socktype, address->ai_protocol);
        if (candidate == INVALID_SOCKET) continue;
        u_long nonblocking = 1;
        ioctlsocket(candidate, FIONBIO, &nonblocking);
        const int result = connect(candidate, address->ai_addr, static_cast<int>(address->ai_addrlen));
        if (result == 0 || WSAGetLastError() == WSAEWOULDBLOCK || WSAGetLastError() == WSAEINPROGRESS) break;
        closesocket(candidate);
        candidate = INVALID_SOCKET;
    }
    FreeAddrInfoA(addresses);
    if (candidate == INVALID_SOCKET) {
        state.status = "TCP-підключення не вдалося";
        return;
    }
    state.socket = candidate;
    state.reply_prefix_size = 0;
    state.reply_decoded = false;
    state.connecting = true;
    state.connected = false;
    state.status = "Підключення...";
    log_line("RTS DSP: TCP " + std::string(state.host.data()) + ":" + state.port.data());
}

void service_socket() {
    if (state.socket == INVALID_SOCKET) return;
    if (state.connecting) {
        fd_set write_set, except_set;
        FD_ZERO(&write_set);
        FD_ZERO(&except_set);
        FD_SET(state.socket, &write_set);
        FD_SET(state.socket, &except_set);
        timeval timeout{};
        if (select(0, nullptr, &write_set, &except_set, &timeout) <= 0) return;
        int error = 0;
        int length = sizeof(error);
        getsockopt(state.socket, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&error), &length);
        if (FD_ISSET(state.socket, &except_set) || error != 0) {
            close_socket("Помилка TCP");
            log_line("RTS DSP: TCP connection failed");
            return;
        }
        state.connecting = false;
        state.connected = true;
        state.status = "TCP підключено; надіслано handshake 0x4500";
        state.tx = initial_packet();
        state.tx_offset = 0;
        {
            std::string bytes;
            char octet[4]{};
            for (const unsigned char byte : state.tx) {
                std::snprintf(octet, sizeof(octet), "%02X ", byte);
                bytes += octet;
            }
            log_line("RTS DSP TX (" + std::to_string(state.tx.size()) + " bytes): " + bytes);
        }
        log_line("RTS DSP: TCP connected; sending 0x4500 / protocol 101");
    }

    if (!state.tx.empty()) {
        const int sent = send(state.socket, state.tx.data() + state.tx_offset,
                              static_cast<int>(state.tx.size() - state.tx_offset), 0);
        if (sent > 0) {
            state.tx_offset += static_cast<std::size_t>(sent);
            if (state.tx_offset == state.tx.size()) {
                state.tx.clear();
                state.tx_offset = 0;
            }
        } else if (sent == SOCKET_ERROR && WSAGetLastError() != WSAEWOULDBLOCK) {
            close_socket("Помилка надсилання");
            return;
        }
    }

    std::array<unsigned char, 2048> buffer{};
    for (;;) {
        const int received = recv(state.socket, reinterpret_cast<char*>(buffer.data()),
                                  static_cast<int>(buffer.size()), 0);
        if (received > 0) {
            char line[128]{};
            std::string hex;
            const int count = received < 48 ? received : 48;
            for (int i = 0; i < count; ++i) {
                std::snprintf(line, sizeof(line), "%02X ", buffer[static_cast<std::size_t>(i)]);
                hex += line;
            }
            if (received > count) hex += "...";
            log_line("RTS DSP RX (" + std::to_string(received) + " bytes): " + hex);
            if (!state.reply_decoded) {
                for (int i = 0; i < received && state.reply_prefix_size < state.reply_prefix.size(); ++i)
                    state.reply_prefix[state.reply_prefix_size++] = buffer[static_cast<std::size_t>(i)];
                if (state.reply_prefix_size == 2) {
                    const std::uint16_t code = static_cast<std::uint16_t>(state.reply_prefix[0]) |
                                               (static_cast<std::uint16_t>(state.reply_prefix[1]) << 8);
                    const char* message = nullptr;
                    switch (code) {
                    case 0x4701: message = "RTS DSP: відмова — ім'я диспетчера вже зайняте."; break;
                    case 0x4702: message = "RTS DSP: відмова — сервер не приймає нових диспетчерів."; break;
                    case 0x4703: message = "RTS DSP: відмова — повторні або дубльовані початкові дані."; break;
                    case 0x4704: message = "RTS DSP: відмова — помилка або несумісна версія рушія."; break;
                    case 0x4705: message = "RTS DSP: відмова — сервер отримав версію протоколу, відмінну від 101 (0x4705)."; break;
                    default: break;
                    }
                    state.reply_decoded = true;
                    if (message) {
                        state.status = message;
                        log_line(message);
                    } else {
                        char code_text[48]{};
                        std::snprintf(code_text, sizeof(code_text), "RTS DSP: невідомий код початкової відповіді 0x%04X", code);
                        log_line(code_text);
                    }
                }
            }
            continue;
        }
        if (received == 0) {
            close_socket("Сервер закрив з'єднання");
            log_line("RTS DSP: server closed the connection");
            return;
        }
        if (WSAGetLastError() == WSAEWOULDBLOCK) break;
        close_socket("З'єднання втрачено");
        log_line("RTS DSP: receive error");
        return;
    }
}

} // namespace

void draw_rts_dsp_panel() {
    service_socket();
    ImGui::SetNextWindowSize(ImVec2(430.0f, 310.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("RTS DSP · незалежне підключення")) {
        ImGui::End();
        return;
    }

    ImGui::InputText("Сервер", state.host.data(), state.host.size());
    ImGui::SameLine();
    ImGui::SetNextItemWidth(72.0f);
    ImGui::InputText("Порт", state.port.data(), state.port.size());
    ImGui::InputText("Диспетчер", state.nick.data(), state.nick.size());

    if (state.socket == INVALID_SOCKET) {
        if (ImGui::Button("Підключити RTS DSP")) begin_connect();
    } else {
        if (ImGui::Button("Відключити RTS DSP")) close_socket("Відключено");
    }
    ImGui::SameLine();
    ImGui::TextUnformatted(state.status.c_str());
    ImGui::Separator();
    ImGui::TextWrapped("Окремий TCP-канал RTS DSP. OpenRTS ServerLink працює незалежно.");
    ImGui::BeginChild("RTS DSP packet log", ImVec2(0, 0), true);
    ImGui::TextUnformatted(state.log.c_str());
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) ImGui::SetScrollHereY(1.0f);
    ImGui::EndChild();
    ImGui::End();
}

} // namespace openrts::arm
