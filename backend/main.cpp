// backend/main.cpp — RelayX Phase 6 backend server entry point.
// Usage: relayx_backend [db_path] [host] [port]
// Defaults: db_path=relayx_backend.db, host=127.0.0.1, port=8080

#include "PacketServer.hpp"

#include <iostream>
#include <string>

int main(int argc, char* argv[]) {
    const std::string db_path  = (argc > 1) ? argv[1] : "relayx_backend.db";
    const std::string host     = (argc > 2) ? argv[2] : "127.0.0.1";
    const int         port     = (argc > 3) ? std::stoi(argv[3]) : 8080;

    std::cout << "RelayX Phase 6 — Backend Server\n";
    std::cout << "================================\n";
    std::cout << "DB   : " << db_path << "\n";
    std::cout << "Listen: " << host << ":" << port << "\n\n";

    try {
        relayx::backend::PacketServer server(db_path);
        std::cout << "Endpoints:\n";
        std::cout << "  POST /api/v1/packets  — ingest packet blob\n";
        std::cout << "  GET  /health          — liveness check\n\n";
        std::cout << "Listening... (Ctrl+C to stop)\n";

        if (!server.listen(host, port)) {
            std::cerr << "[backend] Failed to bind " << host << ":" << port << "\n";
            return 1;
        }
    } catch (const std::exception& ex) {
        std::cerr << "[backend] Fatal: " << ex.what() << "\n";
        return 1;
    }
    return 0;
}
