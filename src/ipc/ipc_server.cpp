#include "ipc/ipc_server.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace bitshade::ipc {

namespace {

void skipWs(const std::string& s, size_t& i) {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) {
        ++i;
    }
}

bool parseJsonString(const std::string& s, size_t& i, std::string& out) {
    if (i >= s.size() || s[i] != '"') return false;
    ++i;
    out.clear();
    while (i < s.size()) {
        char ch = s[i++];
        if (ch == '"') return true;
        if (ch == '\\') {
            if (i >= s.size()) return false;
            char esc = s[i++];
            switch (esc) {
                case '"':  out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/':  out.push_back('/'); break;
                case 'b':  out.push_back('\b'); break;
                case 'f':  out.push_back('\f'); break;
                case 'n':  out.push_back('\n'); break;
                case 'r':  out.push_back('\r'); break;
                case 't':  out.push_back('\t'); break;
                case 'u': {
                    if (i + 4 > s.size()) return false;
                    uint32_t cp = 0;
                    for (int k = 0; k < 4; ++k) {
                        char h = s[i++];
                        cp <<= 4;
                        if (h >= '0' && h <= '9') cp |= static_cast<uint32_t>(h - '0');
                        else if (h >= 'a' && h <= 'f') cp |= static_cast<uint32_t>(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') cp |= static_cast<uint32_t>(h - 'A' + 10);
                        else return false;
                    }
                    if (cp <= 0x7F) {
                        out.push_back(static_cast<char>(cp));
                    } else if (cp <= 0x7FF) {
                        out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
                        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                    } else {
                        out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
                        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                    }
                    break;
                }
                default: out.push_back(esc); break;
            }
        } else {
            out.push_back(ch);
        }
    }
    return false;
}

bool parseJsonScalar(const std::string& s, size_t& i, IpcValue& out, std::string* raw_token = nullptr) {
    skipWs(s, i);
    if (i >= s.size()) return false;
    size_t start = i;

    if (s[i] == '"') {
        std::string str;
        if (!parseJsonString(s, i, str)) return false;
        if (raw_token) *raw_token = IpcServer::jsonEscapeString(str);
        out = IpcValue::makeString(std::move(str));
        return true;
    }
    if (s.compare(i, 4, "true") == 0) {
        i += 4;
        if (raw_token) *raw_token = "true";
        out = IpcValue::makeBool(true);
        return true;
    }
    if (s.compare(i, 5, "false") == 0) {
        i += 5;
        if (raw_token) *raw_token = "false";
        out = IpcValue::makeBool(false);
        return true;
    }
    if (s.compare(i, 4, "null") == 0) {
        i += 4;
        if (raw_token) *raw_token = "null";
        out = IpcValue::makeNull();
        return true;
    }
    if (s[i] == '-' || (s[i] >= '0' && s[i] <= '9')) {
        const char* begin = s.c_str() + i;
        char* end = nullptr;
        double val = std::strtod(begin, &end);
        if (end == begin) return false;
        i = static_cast<size_t>(end - s.c_str());
        if (raw_token) *raw_token = s.substr(start, i - start);
        out = IpcValue::makeNumber(val);
        return true;
    }
    return false;
}

bool skipUnknownJsonValue(const std::string& s, size_t& i);

bool skipBalanced(const std::string& s, size_t& i, char open_ch, char close_ch) {
    if (i >= s.size() || s[i] != open_ch) return false;
    ++i;
    skipWs(s, i);
    if (i < s.size() && s[i] == close_ch) {
        ++i;
        return true;
    }
    while (i < s.size()) {
        if (open_ch == '{') {
            std::string dummy;
            skipWs(s, i);
            if (!parseJsonString(s, i, dummy)) return false;
            skipWs(s, i);
            if (i >= s.size() || s[i] != ':') return false;
            ++i;
        }
        if (!skipUnknownJsonValue(s, i)) return false;
        skipWs(s, i);
        if (i >= s.size()) return false;
        if (s[i] == ',') {
            ++i;
            continue;
        }
        if (s[i] == close_ch) {
            ++i;
            return true;
        }
        return false;
    }
    return false;
}

bool skipUnknownJsonValue(const std::string& s, size_t& i) {
    skipWs(s, i);
    if (i >= s.size()) return false;
    if (s[i] == '{') return skipBalanced(s, i, '{', '}');
    if (s[i] == '[') return skipBalanced(s, i, '[', ']');
    IpcValue tmp;
    return parseJsonScalar(s, i, tmp);
}

std::string normalizeAddress(const std::string& addr) {
#ifdef _WIN32
    if (addr.empty()) return "";
    if (addr.find('\\') == std::string::npos && addr.find('/') == std::string::npos) {
        return "\\\\.\\pipe\\" + addr;
    }
    return addr;
#else
    return addr;
#endif
}

} // namespace

std::string IpcServer::jsonEscapeString(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 4);
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
    return out;
}

std::string IpcValue::toJson() const {
    switch (type) {
        case Type::Null:
            return "null";
        case Type::Bool:
            return bool_val ? "true" : "false";
        case Type::Number: {
            if (!std::isfinite(num_val)) return "null";
            std::ostringstream oss;
            oss << num_val;
            return oss.str();
        }
        case Type::String:
            return IpcServer::jsonEscapeString(str_val);
    }
    return "null";
}

bool IpcServer::parseCommandLine(const std::string& line, IpcCommandRequest& out_req) {
    out_req = IpcCommandRequest{};
    size_t i = 0;
    skipWs(line, i);
    if (i >= line.size()) return false;

    // JSON object format: {"command": ["cmd", arg1, ...], "request_id": 1}
    if (line[i] == '{') {
        ++i;
        bool saw_command = false;
        std::vector<IpcValue> cmd_elems;

        skipWs(line, i);
        if (i < line.size() && line[i] == '}') return false;

        while (i < line.size()) {
            std::string key;
            skipWs(line, i);
            if (!parseJsonString(line, i, key)) return false;
            skipWs(line, i);
            if (i >= line.size() || line[i] != ':') return false;
            ++i;
            skipWs(line, i);

            if (key == "command") {
                if (i >= line.size() || line[i] != '[') return false;
                ++i;
                skipWs(line, i);
                if (i < line.size() && line[i] == ']') {
                    ++i;
                    return false;
                }
                while (i < line.size()) {
                    IpcValue elem;
                    if (!parseJsonScalar(line, i, elem)) return false;
                    cmd_elems.push_back(std::move(elem));
                    skipWs(line, i);
                    if (i >= line.size()) return false;
                    if (line[i] == ',') {
                        ++i;
                        continue;
                    }
                    if (line[i] == ']') {
                        ++i;
                        break;
                    }
                    return false;
                }
                saw_command = true;
            } else if (key == "request_id") {
                IpcValue req_val;
                std::string raw;
                if (!parseJsonScalar(line, i, req_val, &raw)) return false;
                if (req_val.type == IpcValue::Type::Number || req_val.type == IpcValue::Type::String) {
                    out_req.request_id_json = std::move(raw);
                }
            } else {
                if (!skipUnknownJsonValue(line, i)) return false;
            }

            skipWs(line, i);
            if (i >= line.size()) return false;
            if (line[i] == ',') {
                ++i;
                continue;
            }
            if (line[i] == '}') {
                ++i;
                break;
            }
            return false;
        }

        if (!saw_command || cmd_elems.empty() || cmd_elems[0].type != IpcValue::Type::String) {
            return false;
        }
        out_req.command = cmd_elems[0].str_val;
        for (size_t k = 1; k < cmd_elems.size(); ++k) {
            out_req.args.push_back(std::move(cmd_elems[k]));
        }
        return !out_req.command.empty();
    }

    // Plain-text fallback: cycle pause / seek 5 / set_property volume 80
    std::vector<std::string> tokens;
    while (i < line.size()) {
        skipWs(line, i);
        if (i >= line.size()) break;
        if (line[i] == '"') {
            std::string quoted;
            if (!parseJsonString(line, i, quoted)) return false;
            tokens.push_back(std::move(quoted));
        } else {
            size_t start = i;
            while (i < line.size() && line[i] != ' ' && line[i] != '\t' && line[i] != '\r' && line[i] != '\n') {
                ++i;
            }
            tokens.push_back(line.substr(start, i - start));
        }
    }
    if (tokens.empty()) return false;
    out_req.command = tokens[0];
    for (size_t k = 1; k < tokens.size(); ++k) {
        const std::string& tok = tokens[k];
        if (tok == "true" || tok == "yes") {
            out_req.args.push_back(IpcValue::makeBool(true));
        } else if (tok == "false" || tok == "no") {
            out_req.args.push_back(IpcValue::makeBool(false));
        } else {
            char* end = nullptr;
            double num = std::strtod(tok.c_str(), &end);
            if (end != tok.c_str() && *end == '\0' && std::isfinite(num)) {
                out_req.args.push_back(IpcValue::makeNumber(num));
            } else {
                out_req.args.push_back(IpcValue::makeString(tok));
            }
        }
    }
    return true;
}

#ifdef _WIN32

struct IpcServer::Impl {
    struct ClientConn {
        uint64_t id{0};
        HANDLE pipe{INVALID_HANDLE_VALUE};
        OVERLAPPED ov_read{};
        HANDLE ev_read{nullptr};
        bool read_pending{false};
        char rx_buf[4096]{};
        std::string line_buf;
        std::deque<std::string> tx_queue;
    };

    std::mutex rx_mutex;
    std::vector<IpcCommandRequest> rx_queue;

    std::mutex tx_mutex;
    std::vector<std::pair<uint64_t, std::string>> pending_unicast;
    std::vector<std::string> pending_broadcast;

    HANDLE ev_stop{nullptr};
    HANDLE ev_wake{nullptr};
    uint64_t next_client_id{1};
    std::jthread worker;
    std::string address;

    HANDLE createPipeInstance() const {
        return CreateNamedPipeA(
            address.c_str(),
            PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
            PIPE_UNLIMITED_INSTANCES,
            65536,
            65536,
            0,
            nullptr
        );
    }

    static void closeClient(ClientConn& c) {
        if (c.pipe != INVALID_HANDLE_VALUE) {
            CancelIoEx(c.pipe, nullptr);
            DisconnectNamedPipe(c.pipe);
            CloseHandle(c.pipe);
            c.pipe = INVALID_HANDLE_VALUE;
        }
        if (c.ev_read) {
            CloseHandle(c.ev_read);
            c.ev_read = nullptr;
        }
    }

    void processRxBytes(ClientConn& c, const char* data, DWORD len) {
        c.line_buf.append(data, len);
        size_t nl = 0;
        while ((nl = c.line_buf.find('\n')) != std::string::npos) {
            std::string line = c.line_buf.substr(0, nl);
            c.line_buf.erase(0, nl + 1);
            IpcCommandRequest req;
            if (IpcServer::parseCommandLine(line, req)) {
                req.client_id = c.id;
                std::lock_guard<std::mutex> lock(rx_mutex);
                rx_queue.push_back(std::move(req));
            }
        }
    }

    bool writeOverlappedLine(HANDLE pipe, const std::string& data) {
        OVERLAPPED ov{};
        ov.hEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
        if (!ov.hEvent) return false;

        DWORD total = 0;
        bool ok = true;
        while (total < data.size()) {
            ResetEvent(ov.hEvent);
            DWORD written = 0;
            BOOL res = WriteFile(
                pipe,
                data.data() + total,
                static_cast<DWORD>(data.size() - total),
                &written,
                &ov
            );
            if (!res) {
                DWORD err = GetLastError();
                if (err != ERROR_IO_PENDING) {
                    ok = false;
                    break;
                }
                HANDLE waits[2] = {ov.hEvent, ev_stop};
                DWORD wr = WaitForMultipleObjects(2, waits, FALSE, 250);
                if (wr != WAIT_OBJECT_0 || !GetOverlappedResult(pipe, &ov, &written, FALSE)) {
                    CancelIoEx(pipe, &ov);
                    ok = false;
                    break;
                }
            }
            if (written == 0) {
                ok = false;
                break;
            }
            total += written;
        }
        CloseHandle(ov.hEvent);
        return ok;
    }

    void run(std::stop_token st, HANDLE first_listen_pipe) {
        HANDLE ev_connect = CreateEventA(nullptr, TRUE, FALSE, nullptr);
        OVERLAPPED ov_connect{};
        ov_connect.hEvent = ev_connect;

        HANDLE listen_pipe = first_listen_pipe;
        bool connect_pending = false;

        auto arm_connect = [&]() -> bool {
            while (!st.stop_requested() && listen_pipe != INVALID_HANDLE_VALUE) {
                ResetEvent(ev_connect);
                std::memset(&ov_connect, 0, sizeof(ov_connect));
                ov_connect.hEvent = ev_connect;
                if (ConnectNamedPipe(listen_pipe, &ov_connect)) {
                    connect_pending = false;
                    return true;
                }
                DWORD err = GetLastError();
                if (err == ERROR_PIPE_CONNECTED) {
                    connect_pending = false;
                    return true;
                }
                if (err == ERROR_IO_PENDING) {
                    connect_pending = true;
                    return false;
                }
                CloseHandle(listen_pipe);
                listen_pipe = createPipeInstance();
            }
            return false;
        };

        std::vector<ClientConn> clients;

        auto accept_client = [&]() {
            ClientConn c;
            c.id = next_client_id++;
            c.pipe = listen_pipe;
            c.ev_read = CreateEventA(nullptr, TRUE, FALSE, nullptr);
            clients.push_back(std::move(c));
            listen_pipe = createPipeInstance();
            connect_pending = false;
        };

        if (arm_connect()) {
            accept_client();
            if (arm_connect()) accept_client();
        }

        while (!st.stop_requested() && WaitForSingleObject(ev_stop, 0) != WAIT_OBJECT_0) {
            if (!connect_pending && listen_pipe != INVALID_HANDLE_VALUE) {
                if (arm_connect()) {
                    accept_client();
                    continue;
                }
            }

            // Arm overlapped reads for all active clients
            for (size_t idx = 0; idx < clients.size();) {
                auto& c = clients[idx];
                bool alive = true;
                while (!c.read_pending && alive) {
                    ResetEvent(c.ev_read);
                    std::memset(&c.ov_read, 0, sizeof(c.ov_read));
                    c.ov_read.hEvent = c.ev_read;
                    DWORD bytes_read = 0;
                    if (ReadFile(c.pipe, c.rx_buf, sizeof(c.rx_buf), &bytes_read, &c.ov_read)) {
                        if (bytes_read > 0) {
                            processRxBytes(c, c.rx_buf, bytes_read);
                        } else {
                            alive = false;
                        }
                    } else {
                        DWORD err = GetLastError();
                        if (err == ERROR_IO_PENDING) {
                            c.read_pending = true;
                        } else {
                            alive = false;
                        }
                    }
                }
                if (!alive) {
                    closeClient(c);
                    clients.erase(clients.begin() + static_cast<std::ptrdiff_t>(idx));
                } else {
                    ++idx;
                }
            }

            // Flush outbound queues
            {
                std::vector<std::pair<uint64_t, std::string>> unicast;
                std::vector<std::string> broadcast;
                {
                    std::lock_guard<std::mutex> lock(tx_mutex);
                    unicast.swap(pending_unicast);
                    broadcast.swap(pending_broadcast);
                }
                for (auto& item : unicast) {
                    for (auto& c : clients) {
                        if (c.id == item.first) {
                            c.tx_queue.push_back(item.second);
                            break;
                        }
                    }
                }
                for (const auto& ev : broadcast) {
                    for (auto& c : clients) {
                        c.tx_queue.push_back(ev);
                    }
                }
            }

            for (size_t idx = 0; idx < clients.size();) {
                auto& c = clients[idx];
                bool alive = true;
                while (!c.tx_queue.empty() && alive) {
                    if (!writeOverlappedLine(c.pipe, c.tx_queue.front())) {
                        alive = false;
                        break;
                    }
                    c.tx_queue.pop_front();
                }
                if (!alive) {
                    closeClient(c);
                    clients.erase(clients.begin() + static_cast<std::ptrdiff_t>(idx));
                } else {
                    ++idx;
                }
            }

            // Wait on stop, wake, connect, and up to MAX waitable client read events
            std::vector<HANDLE> waits;
            waits.push_back(ev_stop);
            waits.push_back(ev_wake);
            if (connect_pending) waits.push_back(ev_connect);
            for (const auto& c : clients) {
                if (c.read_pending && waits.size() < MAXIMUM_WAIT_OBJECTS) {
                    waits.push_back(c.ev_read);
                }
            }

            DWORD wr = WaitForMultipleObjects(static_cast<DWORD>(waits.size()), waits.data(), FALSE, 50);
            if (wr == WAIT_OBJECT_0) break;

            if (connect_pending && WaitForSingleObject(ev_connect, 0) == WAIT_OBJECT_0) {
                DWORD dummy = 0;
                if (GetOverlappedResult(listen_pipe, &ov_connect, &dummy, FALSE)) {
                    accept_client();
                } else {
                    CloseHandle(listen_pipe);
                    listen_pipe = createPipeInstance();
                    connect_pending = false;
                }
            }

            for (size_t idx = 0; idx < clients.size();) {
                auto& c = clients[idx];
                if (c.read_pending && WaitForSingleObject(c.ev_read, 0) == WAIT_OBJECT_0) {
                    DWORD bytes_read = 0;
                    c.read_pending = false;
                    if (GetOverlappedResult(c.pipe, &c.ov_read, &bytes_read, FALSE) && bytes_read > 0) {
                        processRxBytes(c, c.rx_buf, bytes_read);
                        ++idx;
                    } else {
                        closeClient(c);
                        clients.erase(clients.begin() + static_cast<std::ptrdiff_t>(idx));
                    }
                } else {
                    ++idx;
                }
            }
        }

        if (listen_pipe != INVALID_HANDLE_VALUE) {
            CancelIoEx(listen_pipe, nullptr);
            CloseHandle(listen_pipe);
        }
        for (auto& c : clients) {
            closeClient(c);
        }
        CloseHandle(ev_connect);
    }
};

#else // POSIX AF_UNIX socket implementation

struct IpcServer::Impl {
    struct ClientConn {
        uint64_t id{0};
        int fd{-1};
        std::string line_buf;
        std::string tx_buf;
    };

    std::mutex rx_mutex;
    std::vector<IpcCommandRequest> rx_queue;

    std::mutex tx_mutex;
    std::vector<std::pair<uint64_t, std::string>> pending_unicast;
    std::vector<std::string> pending_broadcast;

    int listen_fd{-1};
    int wake_pipe[2]{-1, -1};
    uint64_t next_client_id{1};
    std::jthread worker;
    std::string address;

    static void setNonBlocking(int fd) {
        int flags = fcntl(fd, F_GETFL, 0);
        if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
        int fd_flags = fcntl(fd, F_GETFD, 0);
        if (fd_flags >= 0) fcntl(fd, F_SETFD, fd_flags | FD_CLOEXEC);
    }

    void wake() {
        if (wake_pipe[1] >= 0) {
            char b = 1;
            ssize_t wr = write(wake_pipe[1], &b, 1);
            (void)wr;
        }
    }

    void processRxBytes(ClientConn& c, const char* data, ssize_t len) {
        c.line_buf.append(data, static_cast<size_t>(len));
        size_t nl = 0;
        while ((nl = c.line_buf.find('\n')) != std::string::npos) {
            std::string line = c.line_buf.substr(0, nl);
            c.line_buf.erase(0, nl + 1);
            IpcCommandRequest req;
            if (IpcServer::parseCommandLine(line, req)) {
                req.client_id = c.id;
                std::lock_guard<std::mutex> lock(rx_mutex);
                rx_queue.push_back(std::move(req));
            }
        }
    }

    void run(std::stop_token st) {
        std::vector<ClientConn> clients;

        while (!st.stop_requested()) {
            {
                std::vector<std::pair<uint64_t, std::string>> unicast;
                std::vector<std::string> broadcast;
                {
                    std::lock_guard<std::mutex> lock(tx_mutex);
                    unicast.swap(pending_unicast);
                    broadcast.swap(pending_broadcast);
                }
                for (auto& item : unicast) {
                    for (auto& c : clients) {
                        if (c.id == item.first) {
                            c.tx_buf += item.second;
                            break;
                        }
                    }
                }
                for (const auto& ev : broadcast) {
                    for (auto& c : clients) {
                        c.tx_buf += ev;
                    }
                }
            }

            std::vector<struct pollfd> pfds;
            pfds.reserve(2 + clients.size());
            pfds.push_back({listen_fd, POLLIN, 0});
            pfds.push_back({wake_pipe[0], POLLIN, 0});
            for (const auto& c : clients) {
                short ev = POLLIN;
                if (!c.tx_buf.empty()) ev |= POLLOUT;
                pfds.push_back({c.fd, ev, 0});
            }

            int pr = poll(pfds.data(), static_cast<nfds_t>(pfds.size()), 50);
            if (pr < 0) {
                if (errno == EINTR) continue;
                break;
            }

            if (pfds[1].revents & POLLIN) {
                char drain[64];
                while (read(wake_pipe[0], drain, sizeof(drain)) > 0) {}
            }

            if (pfds[0].revents & POLLIN) {
                while (true) {
                    int cfd = accept(listen_fd, nullptr, nullptr);
                    if (cfd < 0) break;
                    setNonBlocking(cfd);
                    ClientConn c;
                    c.id = next_client_id++;
                    c.fd = cfd;
                    clients.push_back(std::move(c));
                }
            }

            for (size_t idx = clients.size(); idx > 0; --idx) {
                size_t ci = idx - 1;
                if (ci + 2 >= pfds.size()) continue;
                short re = pfds[ci + 2].revents;
                auto& c = clients[ci];
                bool alive = true;

                if (re & POLLIN) {
                    char buf[4096];
                    while (true) {
                        ssize_t n = recv(c.fd, buf, sizeof(buf), 0);
                        if (n > 0) {
                            processRxBytes(c, buf, n);
                        } else if (n == 0) {
                            alive = false;
                            break;
                        } else {
                            if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                                alive = false;
                            }
                            break;
                        }
                    }
                }

                if (alive && !c.tx_buf.empty() && (re & POLLOUT)) {
                    while (!c.tx_buf.empty()) {
                        ssize_t sent = send(c.fd, c.tx_buf.data(), c.tx_buf.size(), MSG_NOSIGNAL);
                        if (sent > 0) {
                            c.tx_buf.erase(0, static_cast<size_t>(sent));
                        } else {
                            if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                                alive = false;
                            }
                            break;
                        }
                    }
                }

                if (!alive || (re & (POLLERR | POLLHUP | POLLNVAL))) {
                    close(c.fd);
                    clients.erase(clients.begin() + static_cast<std::ptrdiff_t>(ci));
                }
            }
        }

        for (auto& c : clients) {
            close(c.fd);
        }
    }
};

#endif

IpcServer::IpcServer()
    : m_impl(std::make_unique<Impl>()) {}

IpcServer::~IpcServer() {
    stop();
}

bool IpcServer::start(const std::string& address) {
    stop();
    m_last_error.clear();

    std::string norm = normalizeAddress(address);
    if (norm.empty()) {
        m_last_error = "Empty IPC address";
        return false;
    }

#ifdef _WIN32
    m_impl->address = norm;
    m_impl->ev_stop = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    m_impl->ev_wake = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    HANDLE first_pipe = m_impl->createPipeInstance();
    if (first_pipe == INVALID_HANDLE_VALUE || !m_impl->ev_stop || !m_impl->ev_wake) {
        m_last_error = "CreateNamedPipeA failed (error " + std::to_string(GetLastError()) + ")";
        if (first_pipe != INVALID_HANDLE_VALUE) CloseHandle(first_pipe);
        if (m_impl->ev_stop) { CloseHandle(m_impl->ev_stop); m_impl->ev_stop = nullptr; }
        if (m_impl->ev_wake) { CloseHandle(m_impl->ev_wake); m_impl->ev_wake = nullptr; }
        return false;
    }

    m_address = norm;
    m_running.store(true);
    m_impl->worker = std::jthread([this, first_pipe](std::stop_token st) {
        m_impl->run(st, first_pipe);
    });
    return true;
#else
    if (norm.size() >= sizeof(sockaddr_un::sun_path)) {
        m_last_error = "IPC socket path too long (max " + std::to_string(sizeof(sockaddr_un::sun_path) - 1) + " chars)";
        return false;
    }

    struct stat st{};
    if (lstat(norm.c_str(), &st) == 0 && S_ISSOCK(st.st_mode)) {
        unlink(norm.c_str());
    }

    int sfd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (sfd < 0) {
        m_last_error = std::string("socket(AF_UNIX) failed: ") + std::strerror(errno);
        return false;
    }
    Impl::setNonBlocking(sfd);

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, norm.c_str(), norm.size() + 1);

    if (bind(sfd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        m_last_error = std::string("bind(") + norm + ") failed: " + std::strerror(errno);
        close(sfd);
        return false;
    }
    if (listen(sfd, 16) != 0) {
        m_last_error = std::string("listen() failed: ") + std::strerror(errno);
        close(sfd);
        unlink(norm.c_str());
        return false;
    }

    if (pipe(m_impl->wake_pipe) != 0) {
        m_last_error = std::string("pipe() failed: ") + std::strerror(errno);
        close(sfd);
        unlink(norm.c_str());
        return false;
    }
    Impl::setNonBlocking(m_impl->wake_pipe[0]);
    Impl::setNonBlocking(m_impl->wake_pipe[1]);

    m_impl->listen_fd = sfd;
    m_impl->address = norm;
    m_address = norm;
    m_running.store(true);
    m_impl->worker = std::jthread([this](std::stop_token token) {
        m_impl->run(token);
    });
    return true;
#endif
}

void IpcServer::stop() {
    if (!m_running.exchange(false)) return;

#ifdef _WIN32
    if (m_impl->ev_stop) SetEvent(m_impl->ev_stop);
    if (m_impl->worker.joinable()) {
        m_impl->worker.request_stop();
        m_impl->worker.join();
    }
    if (m_impl->ev_stop) { CloseHandle(m_impl->ev_stop); m_impl->ev_stop = nullptr; }
    if (m_impl->ev_wake) { CloseHandle(m_impl->ev_wake); m_impl->ev_wake = nullptr; }
#else
    if (m_impl->worker.joinable()) {
        m_impl->worker.request_stop();
        m_impl->wake();
        m_impl->worker.join();
    }
    if (m_impl->listen_fd >= 0) {
        close(m_impl->listen_fd);
        m_impl->listen_fd = -1;
    }
    if (m_impl->wake_pipe[0] >= 0) { close(m_impl->wake_pipe[0]); m_impl->wake_pipe[0] = -1; }
    if (m_impl->wake_pipe[1] >= 0) { close(m_impl->wake_pipe[1]); m_impl->wake_pipe[1] = -1; }
    if (!m_address.empty()) {
        unlink(m_address.c_str());
    }
#endif
}

std::vector<IpcCommandRequest> IpcServer::pollCommands() {
    std::vector<IpcCommandRequest> out;
    std::lock_guard<std::mutex> lock(m_impl->rx_mutex);
    out.swap(m_impl->rx_queue);
    return out;
}

void IpcServer::sendRawToClient(uint64_t client_id, const std::string& json_line) {
    if (!m_running.load()) return;
    std::string framed = json_line;
    if (framed.empty() || framed.back() != '\n') framed.push_back('\n');

    {
        std::lock_guard<std::mutex> lock(m_impl->tx_mutex);
        m_impl->pending_unicast.emplace_back(client_id, std::move(framed));
    }
#ifdef _WIN32
    if (m_impl->ev_wake) SetEvent(m_impl->ev_wake);
#else
    m_impl->wake();
#endif
}

void IpcServer::sendResponse(
    uint64_t client_id,
    const std::string& request_id_json,
    const std::string& error_str,
    const IpcValue* data
) {
    std::string out = "{";
    if (data) {
        out += "\"data\":";
        out += data->toJson();
        out += ",";
    }
    if (!request_id_json.empty()) {
        out += "\"request_id\":";
        out += request_id_json;
        out += ",";
    }
    out += "\"error\":";
    out += jsonEscapeString(error_str);
    out += "}";
    sendRawToClient(client_id, out);
}

void IpcServer::broadcastEvent(const std::string& event_name, const std::string& extra_fields_json) {
    if (!m_running.load()) return;
    std::string out = "{\"event\":";
    out += jsonEscapeString(event_name);
    if (!extra_fields_json.empty()) {
        out += ",";
        out += extra_fields_json;
    }
    out += "}\n";

    {
        std::lock_guard<std::mutex> lock(m_impl->tx_mutex);
        m_impl->pending_broadcast.push_back(std::move(out));
    }
#ifdef _WIN32
    if (m_impl->ev_wake) SetEvent(m_impl->ev_wake);
#else
    m_impl->wake();
#endif
}

} // namespace bitshade::ipc
