#pragma once
#include <cstdint>

namespace kv {
    class Server {
        public:
            // Creates, binds, and listens in the socket
            explicit Server(std::uint16_t port);
            ~Server();

            // Prevent copying
            Server(const Server&) = delete;
            Server& operator=(const Server&) = delete;

            // Accepts clients one at a time, runs until process is killed
            void run();

        private:
            // Reads commands from one client and sends replies until disconnects
            void serve_client(int client_fd);

            std::uint16_t port_;
            int listen_fd_ = -1;
    };
}