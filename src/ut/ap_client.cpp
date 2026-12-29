// Archipelago client: JSON over a WebSocket, https://github.com/ArchipelagoMW/Archipelago/blob/main/docs/network%20protocol.md

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <stdexcept>
#include <thread>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#define poll WSAPoll
using socket_t = SOCKET;
#else
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
static int closesocket(int fd) { return ::close(fd); }
#define INVALID_SOCKET (-1)
using socket_t = int;
#endif

#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/ssl.h>

#include "json/json.hpp"

#include "ap.h"
#include "randomizer.h"
#include "settings.h"

namespace {
using ap::ItemInfo;
using ap::LocationInfo;
using ap::Shadow;
#include "ap_data.inl"

using json = nlohmann::json;
using Clock = std::chrono::steady_clock;

constexpr size_t max_message = 64 * 1024 * 1024;

// ---- WebSocket ----

class WebSocket {
public:
    WebSocket(const std::string& host, const std::string& port, bool tls, const std::atomic_bool& cancel) : cancel(cancel) {
        try {
            open(host, port);
            if (tls) {
                start_tls(host);
            }
            handshake(host + ":" + port);
        } catch (...) {
            cleanup();
            throw;
        }
    }
    // Only a page, over a secure connection
    static std::string get_page(const std::string& host, const std::string& path, const std::atomic_bool& cancel) {
        WebSocket page(host, cancel);
        page.write_all("GET " + path + " HTTP/1.0\r\nHost: " + host + "\r\nUser-Agent: UTRecompiled\r\nAccept: */*\r\n\r\n");
        size_t body = std::string::npos, size = std::string::npos;
        while (body == std::string::npos || page.input.size() - body < size) {
            if (page.input.size() > (4 << 20)) throw std::runtime_error("the page is too big");
            page.wait_or_throw(POLLIN);
            char chunk[16384];
            int n;
            try {
                n = page.read_some(chunk, sizeof(chunk));
            } catch (const std::exception&) {
                if (body == std::string::npos || size != std::string::npos) throw;
                break; // without a length this is the end
            }
            if (n > 0) page.input.append(chunk, n);
            if (body == std::string::npos && (body = page.input.find("\r\n\r\n")) != std::string::npos) {
                std::string head = page.input.substr(0, body);
                body += 4;
                if (head.compare(0, 7, "HTTP/1.") != 0 || head.compare(8, 4, " 200") != 0) throw std::runtime_error("the answer was " + head.substr(0, head.find('\r')));
                std::transform(head.begin(), head.end(), head.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (size_t at = head.find("\ncontent-length:"); at != std::string::npos) size = std::strtoul(head.c_str() + at + 16, nullptr, 10);
            }
        }
        return page.input.substr(body);
    }
    ~WebSocket() { cleanup(); }
    WebSocket(const WebSocket&) = delete;

    void send(const std::string& text) { send_frame(1, text); }
    void ping() { send_frame(9, ""); }
    void close() { try { send_frame(8, std::string("\x03\xe8", 2)); } catch (const std::exception&) {} }

    // Waits up to timeout_ms, false when there's no complete message yet
    bool receive(std::string* out, int timeout_ms) {
        while (true) {
            if (parse_frame(out)) {
                return true;
            }
            if (!wait(POLLIN, timeout_ms)) {
                return false;
            }
            char chunk[16384];
            int n = read_some(chunk, sizeof(chunk));
            if (n < 0) {
                return false;
            }
            input.append(chunk, n);
            timeout_ms = 0;
        }
    }

private:
    WebSocket(const std::string& host, const std::atomic_bool& cancel) : cancel(cancel) {
        try {
            open(host, "443");
            start_tls(host);
        } catch (...) {
            cleanup();
            throw;
        }
    }

    const std::atomic_bool& cancel;
    socket_t fd = INVALID_SOCKET;
    SSL_CTX* ctx = nullptr;
    SSL* ssl = nullptr;
    std::string input, message;

    void cleanup() {
        if (ssl != nullptr) SSL_free(ssl);
        if (ctx != nullptr) SSL_CTX_free(ctx);
        if (fd != INVALID_SOCKET) closesocket(fd);
        ssl = nullptr;
        ctx = nullptr;
        fd = INVALID_SOCKET;
    }

    bool wait(short events, int timeout_ms) {
        if (events == POLLIN && ssl != nullptr && SSL_pending(ssl) > 0) {
            return true;
        }
        pollfd p{};
        p.fd = fd;
        p.events = events;
        return poll(&p, 1, timeout_ms) > 0;
    }

    void wait_or_throw(short events) {
        for (int i = 0; i < 100; i++) { // 10 seconds
            if (cancel) throw std::runtime_error("cancelled");
            if (wait(events, 100)) return;
        }
        throw std::runtime_error("the server doesn't answer");
    }

    void open(const std::string& host, const std::string& port) {
        addrinfo hints{}, *list = nullptr;
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        if (getaddrinfo(host.c_str(), port.c_str(), &hints, &list) != 0 || list == nullptr) {
            throw std::runtime_error("can't find " + host);
        }
        for (addrinfo* a = list; a != nullptr && fd == INVALID_SOCKET; a = a->ai_next) {
            fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
            if (fd == INVALID_SOCKET) {
                continue;
            }
#ifdef _WIN32
            DWORD limit = 10000;
#else
            timeval limit{ 10, 0 };
#endif
            setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&limit), sizeof(limit));
            setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&limit), sizeof(limit));
            if (::connect(fd, a->ai_addr, static_cast<int>(a->ai_addrlen)) != 0) {
                closesocket(fd);
                fd = INVALID_SOCKET;
            }
        }
        freeaddrinfo(list);
        if (fd == INVALID_SOCKET) {
            throw std::runtime_error("can't connect to " + host + ":" + port);
        }
    }

    void start_tls(const std::string& host) {
        ctx = SSL_CTX_new(TLS_client_method());
        if (ctx == nullptr) throw std::runtime_error("can't start TLS");
        SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);
        SSL_CTX_set_default_verify_paths(ctx);
#ifdef _WIN32
        SSL_CTX_load_verify_store(ctx, "org.openssl.winstore://"); // Windows keeps the certificates in a store of its own
#endif
        SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, nullptr);
        ssl = SSL_new(ctx);
        SSL_set_tlsext_host_name(ssl, host.c_str());
        X509_VERIFY_PARAM_set1_host(SSL_get0_param(ssl), host.c_str(), 0);
        SSL_set_fd(ssl, static_cast<int>(fd));
        ERR_clear_error();
        if (SSL_connect(ssl) != 1) {
            long verify = SSL_get_verify_result(ssl);
            throw std::runtime_error(verify != X509_V_OK
                ? std::string("the server's certificate isn't valid: ") + X509_verify_cert_error_string(verify)
                : "no secure connection");
        }
    }

    // -1 when there's nothing after all
    int read_some(char* data, int size) {
        int n;
        if (ssl != nullptr) {
            ERR_clear_error();
            n = SSL_read(ssl, data, size);
            if (n <= 0 && SSL_get_error(ssl, n) == SSL_ERROR_WANT_READ) return -1;
        } else {
            n = static_cast<int>(recv(fd, data, size, 0));
        }
        if (n <= 0) throw std::runtime_error("the server closed the connection");
        return n;
    }

    void write_all(const std::string& data) {
        size_t done = 0;
        while (done < data.size()) {
            int size = static_cast<int>(std::min<size_t>(data.size() - done, 1 << 20));
            int n;
            if (ssl != nullptr) {
                ERR_clear_error();
                n = SSL_write(ssl, data.data() + done, size);
            } else {
#ifdef MSG_NOSIGNAL
                n = static_cast<int>(::send(fd, data.data() + done, size, MSG_NOSIGNAL));
#else
                n = static_cast<int>(::send(fd, data.data() + done, size, 0));
#endif
            }
            if (n <= 0) throw std::runtime_error("lost the connection");
            done += n;
        }
    }

    static std::string base64(const unsigned char* data, int size) {
        std::string out(4 * ((size + 2) / 3) + 1, '\0');
        out.resize(EVP_EncodeBlock(reinterpret_cast<unsigned char*>(out.data()), data, size));
        return out;
    }

    void handshake(const std::string& host) {
        unsigned char nonce[16];
        if (RAND_bytes(nonce, sizeof(nonce)) != 1) throw std::runtime_error("no random numbers");
        std::string key = base64(nonce, sizeof(nonce));
        write_all("GET / HTTP/1.1\r\nHost: " + host + "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                  "Sec-WebSocket-Key: " + key + "\r\nSec-WebSocket-Version: 13\r\n\r\n");
        size_t end;
        while ((end = input.find("\r\n\r\n")) == std::string::npos) {
            if (input.size() > 65536) throw std::runtime_error("this isn't an Archipelago server");
            wait_or_throw(POLLIN);
            char chunk[4096];
            int n = read_some(chunk, sizeof(chunk));
            if (n > 0) input.append(chunk, n);
        }
        std::string head = input.substr(0, end);
        input.erase(0, end + 4);

        std::string accept = key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
        unsigned char digest[EVP_MAX_MD_SIZE];
        unsigned int digest_size = 0;
        EVP_Digest(accept.data(), accept.size(), digest, &digest_size, EVP_sha1(), nullptr);
        if (head.compare(0, 12, "HTTP/1.1 101") != 0 ||
            head.find(base64(digest, static_cast<int>(digest_size))) == std::string::npos) {
            throw std::runtime_error("this isn't an Archipelago server");
        }
    }

    void send_frame(int opcode, const std::string& data) {
        std::string frame(1, static_cast<char>(0x80 | opcode));
        size_t size = data.size();
        int bytes = size < 126 ? 0 : size < 65536 ? 2 : 8;
        frame += static_cast<char>(0x80 | (bytes == 0 ? size : bytes == 2 ? 126 : 127));
        for (int i = bytes - 1; i >= 0; i--) {
            frame += static_cast<char>(static_cast<uint64_t>(size) >> (8 * i));
        }
        unsigned char mask[4];
        if (RAND_bytes(mask, sizeof(mask)) != 1) throw std::runtime_error("no random numbers");
        frame.append(reinterpret_cast<char*>(mask), 4);
        for (size_t i = 0; i < size; i++) {
            frame += static_cast<char>(data[i] ^ mask[i & 3]);
        }
        write_all(frame);
    }

    bool parse_frame(std::string* out) {
        while (true) {
            auto byte = [this](size_t i) { return static_cast<uint64_t>(static_cast<unsigned char>(input[i])); };
            if (input.size() < 2) return false;
            int opcode = byte(0) & 15;
            bool last = byte(0) & 0x80;
            if ((byte(0) & 0x70) || (byte(1) & 0x80)) throw std::runtime_error("bad data from the server");
            uint64_t size = byte(1) & 0x7F;
            size_t head = 2;
            if (size >= 126) {
                int bytes = size == 126 ? 2 : 8;
                if (input.size() < head + bytes) return false;
                size = 0;
                for (int i = 0; i < bytes; i++) size = size << 8 | byte(head + i);
                head += bytes;
            }
            if (size > max_message || message.size() + size > max_message) throw std::runtime_error("message too long");
            if (input.size() < head + size) return false;
            std::string data = input.substr(head, size);
            input.erase(0, head + size);
            switch (opcode) {
                case 0: case 1: case 2:
                    message += data;
                    if (last) {
                        out->swap(message);
                        message.clear();
                        return true;
                    }
                    break;
                case 8: throw std::runtime_error("the server closed the connection");
                case 9: send_frame(10, data); break;
                default: break;
            }
        }
    }
};

// ---- state ----

struct Scout { int64_t item; int player; };

struct State {
    std::mutex mutex;
    std::condition_variable wake;
    std::thread thread;
    std::filesystem::path file;
    ap::Settings settings;
    bool wanted = false; // connect, and stay connected
    int generation = 0;  // goes up with every connect and disconnect
    std::atomic_bool cancel = false, stop = false;

    ap::Status status = ap::Status::Off;
    std::string status_text = "Not connected";
    uint32_t seed_tag = 0;
    int slot = 0, team = 0;
    std::map<int, std::string> players, player_games;
    std::map<std::string, std::map<int64_t, std::string>> item_names;
    std::vector<Scout> received;
    std::vector<int> received_from;
    std::map<int64_t, Scout> scouts;
    std::set<int> checks; // wanted on the server for this connection's seed
    std::deque<std::string> outgoing;
    bool goal = false;

    ~State() {
        stop = true;
        cancel = true;
        wake.notify_all();
        if (thread.joinable()) thread.join();
    }
};

State& state() {
    static State s;
    return s;
}

// all of these want the mutex held

void set_status(ap::Status status, const std::string& text) {
    State& s = state();
    if (s.status_text != text) {
        fprintf(stderr, "archipelago: %s\n", text.c_str());
    }
    s.status = status;
    s.status_text = text;
}

void queue(const json& packet) {
    state().outgoing.push_back(json::array({ packet }).dump());
}

std::string player_name(int player) {
    auto it = state().players.find(player);
    return it != state().players.end() ? it->second : player == 0 ? "the server" : "player " + std::to_string(player);
}

std::string item_name(int64_t item, int player) {
    State& s = state();
    if (player == s.slot && item >= base_id && item < base_id + static_cast<int64_t>(std::size(item_table))) {
        return item_table[item - base_id].name;
    }
    auto names = s.item_names.find(s.player_games.count(player) ? s.player_games[player] : "");
    if (names != s.item_names.end()) {
        auto name = names->second.find(item);
        if (name != names->second.end()) return name->second;
    }
    return "an item";
}

uint32_t hash_text(const std::string& text) {
    uint32_t hash = 2166136261u;
    for (unsigned char c : text) hash = (hash ^ c) * 16777619u;
    return hash != 0 ? hash : 1;
}

void queue_checks() {
    State& s = state();
    json list = json::array();
    for (int location : s.checks) list.push_back(base_id + location);
    if (!list.empty()) queue({ { "cmd", "LocationChecks" }, { "locations", list } });
}

void queue_goal() {
    queue({ { "cmd", "StatusUpdate" }, { "status", 30 } });
}

// Returns false when the server doesn't want us and trying again is pointless
bool handle(const json& packet, std::string* seed) {
    State& s = state();
    std::string cmd = packet.value("cmd", "");
    if (cmd == "RoomInfo") {
        *seed = packet.value("seed_name", "");
        char uuid[17];
        static const uint64_t id = std::random_device{}() | static_cast<uint64_t>(std::random_device{}()) << 32;
        snprintf(uuid, sizeof(uuid), "%016llx", static_cast<unsigned long long>(id));
        queue({ { "cmd", "Connect" }, { "game", game_name }, { "name", s.settings.slot },
                { "password", s.settings.password }, { "uuid", uuid }, { "items_handling", 7 },
                { "tags", json::array() }, { "slot_data", false },
                { "version", { { "major", 0 }, { "minor", 5 }, { "build", 0 }, { "class", "Version" } } } });
    } else if (cmd == "ConnectionRefused") {
        std::string why;
        for (const json& error : packet.value("errors", json::array())) {
            std::string e = error.get<std::string>();
            why += why.empty() ? "" : ", ";
            why += e == "InvalidSlot" ? "there's no player with that name" :
                   e == "InvalidGame" ? "that player plays a different game" :
                   e == "InvalidPassword" ? "wrong password" :
                   e == "IncompatibleVersion" ? "the server needs a newer version" : e;
        }
        s.wanted = false;
        set_status(ap::Status::Refused, "Refused: " + (why.empty() ? std::string("no reason given") : why));
        return false;
    } else if (cmd == "Connected") {
        s.slot = packet.at("slot").get<int>();
        s.team = packet.value("team", 0);
        s.players.clear();
        s.player_games.clear();
        for (const json& player : packet.at("players")) {
            if (player.value("team", 0) == s.team) {
                s.players[player.at("slot").get<int>()] = player.value("alias", player.value("name", "?"));
            }
        }
        std::set<std::string> games;
        const json slot_info = packet.value("slot_info", json::object());
        for (const auto& [slot, info] : slot_info.items()) {
            std::string game = info.value("game", "");
            s.player_games[std::atoi(slot.c_str())] = game;
            if (!s.item_names.count(game)) games.insert(game);
        }
        for (const std::string& game : games) { // one at a time, some are big
            queue({ { "cmd", "GetDataPackage" }, { "games", json::array({ game }) } });
        }
        json all = json::array();
        for (const char* list : { "missing_locations", "checked_locations" }) {
            for (const json& location : packet.value(list, json::array())) all.push_back(location);
        }
        queue({ { "cmd", "LocationScouts" }, { "locations", all }, { "create_as_hint", 0 } });
        s.received.clear();
        s.received_from.clear();
        s.scouts.clear();
        uint32_t tag = hash_text(*seed + "\n" + std::to_string(s.team) + "\n" + std::to_string(s.slot));
        if (s.seed_tag != tag) { // checks made for another seed don't belong here
            s.checks.clear();
            s.goal = false;
        }
        s.seed_tag = tag;
        queue_checks();
        if (s.goal) queue_goal();
        set_status(ap::Status::Connected, "Connected as " + s.settings.slot);
    } else if (cmd == "ReceivedItems") {
        size_t index = packet.at("index").get<size_t>();
        if (index > s.received.size()) { // missed some
            queue({ { "cmd", "Sync" } });
            return true;
        }
        s.received.resize(index);
        s.received_from.resize(index);
        for (const json& item : packet.at("items")) {
            s.received.push_back({ item.at("item").get<int64_t>(), s.slot });
            s.received_from.push_back(item.value("player", 0));
        }
    } else if (cmd == "LocationInfo") {
        for (const json& item : packet.at("locations")) {
            s.scouts[item.at("location").get<int64_t>()] = { item.at("item").get<int64_t>(), item.value("player", 0) };
        }
    } else if (cmd == "DataPackage") {
        const json games = packet.at("data").value("games", json::object());
        for (const auto& [game, data] : games.items()) {
            auto& names = s.item_names[game];
            const json ids = data.value("item_name_to_id", json::object());
            for (const auto& [name, id] : ids.items()) names[id.get<int64_t>()] = name;
        }
    } else if (cmd == "RoomUpdate") {
        for (const json& player : packet.value("players", json::array())) {
            if (player.value("team", 0) == s.team) {
                s.players[player.at("slot").get<int>()] = player.value("alias", player.value("name", "?"));
            }
        }
    }
    return true;
}

struct Address { std::string host, port; int tls; }; // tls: 1 yes, 0 no, -1 find out

Address parse_address(std::string text) {
    Address a{ "", "38281", -1 };
    if (text.rfind("wss://", 0) == 0) { a.tls = 1; text.erase(0, 6); }
    else if (text.rfind("ws://", 0) == 0) { a.tls = 0; text.erase(0, 5); }
    while (!text.empty() && (text.back() == '/' || text.back() == ' ')) text.pop_back();
    while (!text.empty() && text.front() == ' ') text.erase(0, 1);
    size_t colon = text.rfind(':');
    if (colon != std::string::npos) {
        a.port = text.substr(colon + 1);
        text.resize(colon);
    }
    a.host = text;
    if (a.tls == -1 && (a.host == "localhost" || a.host == "127.0.0.1")) a.tls = 0;
    return a;
}

std::unique_ptr<WebSocket> open_socket(const Address& a, const std::atomic_bool& cancel) {
    if (a.tls != -1) {
        return std::make_unique<WebSocket>(a.host, a.port, a.tls == 1, cancel);
    }
    std::string first;
    try {
        return std::make_unique<WebSocket>(a.host, a.port, true, cancel);
    } catch (const std::exception& e) {
        first = e.what();
        // a bad certificate is a reason to stop, not to go on without one
        if (first.find("certificate") != std::string::npos || first.rfind("can't", 0) == 0) throw;
    }
    return std::make_unique<WebSocket>(a.host, a.port, false, cancel);
}

// Until the connection ends, returns false when it shouldn't be tried again
bool run_connection(const Address& address, int generation) {
    State& s = state();
    std::unique_ptr<WebSocket> socket = open_socket(address, s.cancel);
    std::string text, seed;
    Clock::time_point last_ping = Clock::now();
    while (true) {
        std::deque<std::string> outgoing;
        {
            std::lock_guard lock{ s.mutex };
            if (s.stop || s.generation != generation) break;
            outgoing.swap(s.outgoing);
        }
        for (const std::string& packet : outgoing) socket->send(packet);
        if (Clock::now() - last_ping > std::chrono::seconds(20)) { // also notices a dead connection
            socket->ping();
            last_ping = Clock::now();
        }
        if (socket->receive(&text, 50)) {
            json packets = json::parse(text);
            std::lock_guard lock{ s.mutex };
            if (s.generation != generation) break;
            for (const json& packet : packets) {
                if (!handle(packet, &seed)) {
                    socket->close();
                    return false;
                }
            }
        }
    }
    socket->close();
    return true;
}

void client_thread() {
    State& s = state();
    std::unique_lock lock{ s.mutex };
    int delay = 2;
    while (!s.stop) {
        if (!s.wanted) {
            s.wake.wait(lock, [&s] { return s.stop || s.wanted; });
            delay = 2;
            continue;
        }
        int generation = s.generation;
        Address address = parse_address(s.settings.server);
        s.outgoing.clear();
        s.cancel = false;
        if (s.status != ap::Status::Connecting) set_status(ap::Status::Connecting, "Connecting to " + s.settings.server);
        lock.unlock();
        std::string error;
        try {
            run_connection(address, generation);
        } catch (const std::exception& e) {
            error = e.what();
        }
        lock.lock();
        s.outgoing.clear();
        if (s.stop || s.generation != generation || !s.wanted) {
            continue;
        }
        if (s.status == ap::Status::Connected) delay = 2;
        set_status(ap::Status::Connecting, "Trying again: " + error);
        s.wake.wait_for(lock, std::chrono::seconds(delay), [&s, generation] { return s.stop || s.generation != generation; });
        delay = std::min(delay * 2, 60);
    }
}

void save_settings() {
    State& s = state();
    // the password stays out of the file
    json j = { { "server", s.settings.server }, { "slot", s.settings.slot },
               { "connect_at_start", s.settings.connect_at_start } };
    ut::write_file(s.file, j.dump(4, ' ', false, json::error_handler_t::replace) + "\n");
}
} // namespace

// ---- interface ----

void ap::init(const std::filesystem::path& config_dir) {
    State& s = state();
#ifdef _WIN32
    WSADATA data;
    WSAStartup(MAKEWORD(2, 2), &data);
#else
    signal(SIGPIPE, SIG_IGN); // OpenSSL writes without MSG_NOSIGNAL
#endif
    s.file = config_dir / "archipelago.json";
    std::ifstream file{ s.file };
    if (file.good()) {
        try {
            json j = json::parse(file);
            s.settings.server = j.value("server", s.settings.server);
            s.settings.slot = j.value("slot", s.settings.slot);
            s.settings.connect_at_start = j.value("connect_at_start", false);
        } catch (const std::exception& e) {
            fprintf(stderr, "archipelago.json ignored: %s\n", e.what());
        }
    }
    s.thread = std::thread(client_thread);

    // UT_AP=server,name,password connects without the window
    if (const char* text = getenv("UT_AP")) {
        Settings settings = s.settings;
        std::string rest = text;
        std::string* parts[] = { &settings.server, &settings.slot, &settings.password };
        for (std::string* part : parts) {
            size_t comma = rest.find(',');
            *part = rest.substr(0, comma);
            rest = comma == std::string::npos ? "" : rest.substr(comma + 1);
        }
        connect(settings);
    } else if (s.settings.connect_at_start && !s.settings.slot.empty() &&
               rando::get_settings().mode == rando::Mode::Archipelago) {
        connect(s.settings);
    }
}

void ap::connect(const Settings& settings) {
    State& s = state();
    std::lock_guard lock{ s.mutex };
    s.settings = settings;
    save_settings();
    s.generation++;
    s.cancel = true;
    s.wanted = true;
    s.seed_tag = 0;
    s.received.clear();
    s.received_from.clear();
    s.checks.clear();
    s.goal = false;
    set_status(Status::Connecting, "Connecting to " + settings.server);
    s.wake.notify_all();
}

void ap::disconnect() {
    State& s = state();
    std::lock_guard lock{ s.mutex };
    s.generation++;
    s.cancel = true;
    s.wanted = false;
    s.seed_tag = 0;
    s.received.clear();
    s.received_from.clear();
    set_status(Status::Off, "Not connected");
    s.wake.notify_all();
}

ap::Settings ap::get_settings() {
    std::lock_guard lock{ state().mutex };
    return state().settings;
}

ap::Status ap::get_status(std::string* text) {
    std::lock_guard lock{ state().mutex };
    if (text != nullptr) *text = state().status_text;
    return state().status;
}

uint32_t ap::get_seed_tag() {
    std::lock_guard lock{ state().mutex };
    return state().seed_tag;
}

size_t ap::get_received_count() {
    std::lock_guard lock{ state().mutex };
    return state().received.size();
}

bool ap::get_received(size_t index, ReceivedItem* out) {
    State& s = state();
    std::lock_guard lock{ s.mutex };
    if (index >= s.received.size()) return false;
    out->item = s.received[index].item - base_id;
    out->from = s.received_from[index] == s.slot ? "" : player_name(s.received_from[index]);
    return true;
}

void ap::send_checks(const std::vector<int>& locations) {
    State& s = state();
    std::lock_guard lock{ s.mutex };
    json fresh = json::array();
    for (int location : locations) {
        if (s.checks.insert(location).second) fresh.push_back(base_id + location);
    }
    if (!fresh.empty() && s.status == Status::Connected) {
        queue({ { "cmd", "LocationChecks" }, { "locations", fresh } });
    }
}

std::string ap::https_get(const std::string& host, const std::string& path) {
    static const std::atomic_bool never = false;
    return WebSocket::get_page(host, path, never);
}

void ap::send_goal() {
    State& s = state();
    std::lock_guard lock{ s.mutex };
    if (!s.goal) {
        s.goal = true;
        if (s.status == Status::Connected) queue_goal();
    }
}

std::string ap::describe_check(int location) {
    State& s = state();
    std::lock_guard lock{ s.mutex };
    auto it = s.scouts.find(base_id + location);
    if (it == s.scouts.end()) return "";
    std::string name = item_name(it->second.item, it->second.player);
    return it->second.player == s.slot ? name : name + " for " + player_name(it->second.player);
}
