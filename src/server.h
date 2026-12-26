#pragma once
#include "resp_parser.h"
#include "keyspace.h"
#include <cstdint>
#include <cstddef>
#include <string>
#include <unordered_map>

namespace kv {
    class Server {
        public:
            // Creates, binds, and listens in the socket
            explicit Server(std::uint16_t port);
            ~Server();

            // Prevent copying
            Server(const Server&) = delete;
            Server& operator=(const Server&) = delete;

            // event loop: wait for ready sockets and handle them, run until process is killed
            void run();

        private:
            struct Client {
                RespParser parser;
                std::string out;
                std::size_t out_sent = 0;
                bool should_close = false;
            };

            void handle_accept(); // accept all pending connections
            void handle_read(int client_fd); // read available bytes, run commands, send
            void handle_write(int client_fd); // send pending outputs
            void close_client(int client_fd); // close fd and remove client


            std::uint16_t port_;
            int listen_fd_ = -1;
            int epoll_fd_ = -1;
            std::unordered_map<int, Client> clients_;
            Keyspace db_;
    };
}