#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace bitshade::ipc {

struct IpcValue {
    enum class Type { Null, Bool, Number, String };

    Type type{Type::Null};
    bool bool_val{false};
    double num_val{0.0};
    std::string str_val;

    static IpcValue makeNull() { return IpcValue{}; }
    static IpcValue makeBool(bool b) {
        IpcValue v;
        v.type = Type::Bool;
        v.bool_val = b;
        return v;
    }
    static IpcValue makeNumber(double n) {
        IpcValue v;
        v.type = Type::Number;
        v.num_val = n;
        return v;
    }
    static IpcValue makeString(std::string s) {
        IpcValue v;
        v.type = Type::String;
        v.str_val = std::move(s);
        return v;
    }

    [[nodiscard]] std::string toJson() const;
};

struct IpcCommandRequest {
    uint64_t client_id{0};
    std::string request_id_json; // Exact serialized JSON token if caller supplied request_id
    std::string command;
    std::vector<IpcValue> args;
};

/**
 * @brief Cross-platform JSON IPC backend server.
 *
 * Uses Named Pipes on Windows (e.g. \\.\pipe\bitshade) and AF_UNIX stream
 * sockets on POSIX/Linux (e.g. /tmp/bitshade.sock) with newline-delimited JSON.
 */
class IpcServer {
public:
    IpcServer();
    ~IpcServer();

    IpcServer(const IpcServer&) = delete;
    IpcServer& operator=(const IpcServer&) = delete;

    /**
     * @brief Start listening on a named pipe or Unix socket path.
     * On Windows, bare names without a backslash prefix are normalized to \\.\pipe\<name>.
     */
    bool start(const std::string& address);

    /**
     * @brief Stop the IPC server and disconnect all clients.
     */
    void stop();

    [[nodiscard]] bool isRunning() const noexcept { return m_running.load(); }
    [[nodiscard]] const std::string& getAddress() const noexcept { return m_address; }
    [[nodiscard]] const std::string& getLastError() const noexcept { return m_last_error; }

    /**
     * @brief Drain queued command requests received from connected clients.
     */
    std::vector<IpcCommandRequest> pollCommands();

    /**
     * @brief Send a JSON reply line to a specific client.
     */
    void sendResponse(
        uint64_t client_id,
        const std::string& request_id_json,
        const std::string& error_str,
        const IpcValue* data = nullptr
    );

    /**
     * @brief Send a preformatted JSON line to a specific client.
     */
    void sendRawToClient(uint64_t client_id, const std::string& json_line);

    /**
     * @brief Broadcast a JSON event object line to all connected clients.
     */
    void broadcastEvent(const std::string& event_name, const std::string& extra_fields_json = "");

    /**
     * @brief Escape a UTF-8 string into a JSON string literal (including quotes).
     */
    static std::string jsonEscapeString(const std::string& s);

    /**
     * @brief Parse one newline-delimited JSON (or space-separated text) command.
     */
    static bool parseCommandLine(const std::string& line, IpcCommandRequest& out_req);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    std::atomic<bool> m_running{false};
    std::string m_address;
    std::string m_last_error;
};

} // namespace bitshade::ipc
