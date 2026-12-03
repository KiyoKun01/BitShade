#include "ipc/ipc_server.hpp"

#include <chrono>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

using namespace bitshade::ipc;

static int testParser() {
    IpcCommandRequest req;

    if (!IpcServer::parseCommandLine(R"({"command":["set_property","volume",75],"request_id":42})", req)) {
        std::cerr << "[!] Failed to parse standard JSON command\n";
        return 1;
    }
    if (req.command != "set_property" || req.request_id_json != "42" ||
        req.args.size() != 2 || req.args[0].str_val != "volume" || req.args[1].num_val != 75.0) {
        std::cerr << "[!] Mismatched parsed JSON fields\n";
        return 1;
    }

    if (!IpcServer::parseCommandLine(R"({"command":["get_property","pause"],"request_id":"abc-1"})", req)) {
        std::cerr << "[!] Failed to parse string request_id JSON\n";
        return 1;
    }
    if (req.command != "get_property" || req.request_id_json != "\"abc-1\"" ||
        req.args.size() != 1 || req.args[0].str_val != "pause") {
        std::cerr << "[!] Mismatched string request_id parsing\n";
        return 1;
    }

    if (!IpcServer::parseCommandLine("seek -5 relative", req) ||
        req.command != "seek" || req.args.size() != 2 ||
        req.args[0].num_val != -5.0 || req.args[1].str_val != "relative") {
        std::cerr << "[!] Failed plain-text command parsing\n";
        return 1;
    }

    if (IpcServer::parseCommandLine(R"({"command":[]})", req)) {
        std::cerr << "[!] Empty command array should be rejected\n";
        return 1;
    }

    return 0;
}

int main() {
    if (testParser() != 0) return 1;

    IpcServer server;
#ifdef _WIN32
    std::string addr = "\\\\.\\pipe\\bitshade_test_" + std::to_string(GetCurrentProcessId());
#else
    std::string addr = "/tmp/bitshade_test_" + std::to_string(getpid()) + ".sock";
#endif

    if (!server.start(addr)) {
        std::cerr << "[!] Failed to start IPC server: " << server.getLastError() << "\n";
        return 1;
    }

#ifdef _WIN32
    HANDLE pipe = INVALID_HANDLE_VALUE;
    for (int i = 0; i < 40; ++i) {
        pipe = CreateFileA(addr.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (pipe != INVALID_HANDLE_VALUE) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
    if (pipe == INVALID_HANDLE_VALUE) {
        std::cerr << "[!] Client failed to connect to named pipe (error " << GetLastError() << ")\n";
        return 1;
    }

    const std::string cmd = "{\"command\":[\"get_property\",\"volume\"],\"request_id\":7}\n";
    DWORD written = 0;
    if (!WriteFile(pipe, cmd.data(), static_cast<DWORD>(cmd.size()), &written, nullptr) || written != cmd.size()) {
        std::cerr << "[!] Client WriteFile failed\n";
        CloseHandle(pipe);
        return 1;
    }

    std::vector<IpcCommandRequest> polled;
    for (int i = 0; i < 40; ++i) {
        polled = server.pollCommands();
        if (!polled.empty()) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    if (polled.size() != 1 || polled[0].command != "get_property" || polled[0].request_id_json != "7") {
        std::cerr << "[!] Server did not receive expected command\n";
        CloseHandle(pipe);
        return 1;
    }

    IpcValue vol = IpcValue::makeNumber(85.0);
    server.sendResponse(polled[0].client_id, polled[0].request_id_json, "success", &vol);
    server.broadcastEvent("pause");

    std::string rx;
    for (int i = 0; i < 40; ++i) {
        DWORD avail = 0;
        if (PeekNamedPipe(pipe, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
            char buf[512];
            DWORD got = 0;
            if (ReadFile(pipe, buf, sizeof(buf), &got, nullptr) && got > 0) {
                rx.append(buf, got);
                if (rx.find("\"event\":\"pause\"") != std::string::npos) break;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CloseHandle(pipe);
#else
    int cfd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (cfd < 0) {
        std::cerr << "[!] Client socket() failed\n";
        return 1;
    }
    sockaddr_un uaddr{};
    uaddr.sun_family = AF_UNIX;
    std::memcpy(uaddr.sun_path, addr.c_str(), addr.size() + 1);

    bool connected = false;
    for (int i = 0; i < 40; ++i) {
        if (connect(cfd, reinterpret_cast<sockaddr*>(&uaddr), sizeof(uaddr)) == 0) {
            connected = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
    if (!connected) {
        std::cerr << "[!] Client connect() failed\n";
        close(cfd);
        return 1;
    }

    const std::string cmd = "{\"command\":[\"get_property\",\"volume\"],\"request_id\":7}\n";
    if (send(cfd, cmd.data(), cmd.size(), 0) != static_cast<ssize_t>(cmd.size())) {
        std::cerr << "[!] Client send() failed\n";
        close(cfd);
        return 1;
    }

    std::vector<IpcCommandRequest> polled;
    for (int i = 0; i < 40; ++i) {
        polled = server.pollCommands();
        if (!polled.empty()) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    if (polled.size() != 1 || polled[0].command != "get_property" || polled[0].request_id_json != "7") {
        std::cerr << "[!] Server did not receive expected command\n";
        close(cfd);
        return 1;
    }

    IpcValue vol = IpcValue::makeNumber(85.0);
    server.sendResponse(polled[0].client_id, polled[0].request_id_json, "success", &vol);
    server.broadcastEvent("pause");

    std::string rx;
    for (int i = 0; i < 40; ++i) {
        char buf[512];
        ssize_t n = recv(cfd, buf, sizeof(buf), MSG_DONTWAIT);
        if (n > 0) {
            rx.append(buf, static_cast<size_t>(n));
            if (rx.find("\"event\":\"pause\"") != std::string::npos) break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    close(cfd);
#endif

    server.stop();

    if (rx.find("\"data\":85") == std::string::npos ||
        rx.find("\"request_id\":7") == std::string::npos ||
        rx.find("\"error\":\"success\"") == std::string::npos ||
        rx.find("\"event\":\"pause\"") == std::string::npos) {
        std::cerr << "[!] Unexpected IPC response stream: " << rx << "\n";
        return 1;
    }

    std::cout << "[+] JSON IPC round-trip & parser test passed\n";
    return 0;
}
