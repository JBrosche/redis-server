#include "server.h"
#include "commands.h"
#include "resp_parser.h"
#include "resp_writer.h"
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <iostream>
#include <string>
#include <cstdio>
#include <variant>
#include <string_view>

namespace kv {
    Server::Server(std::uint16_t port) : port_(port) {
        listen_fd_ = socket(AF_INET, SOCK_STREAM, 0);
        if (listen_fd_ == -1) {
            perror("Socket creation failed");
            std::exit(EXIT_FAILURE);
        }

        int reuse = 1;
        // Lets server restart immediately instead of failing
        if (setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) == -1) {
            perror("setsockopt");
            std::exit(EXIT_FAILURE);
        }

        // Loopback only
        sockaddr_in server_address{};
        server_address.sin_family = AF_INET;
        server_address.sin_port = htons(port_);
        server_address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

        if (bind(listen_fd_, reinterpret_cast<sockaddr*>(&server_address), sizeof(server_address)) == -1) {
            perror("bind");
            std::exit(EXIT_FAILURE);
        }

        // 511 matches Redis's default backlog
        if (listen(listen_fd_, 511) == -1) {
            perror("listen");
            std::exit(EXIT_FAILURE);
        }
    }

    Server::~Server() {
        if (listen_fd_ != -1) {
            close(listen_fd_);
        }
    }

    void Server::run() {
        while (true) {
            int client_fd = accept(listen_fd_, nullptr, nullptr);
            if (client_fd == -1) {
                perror("accept");
                continue; // Fail on one client doesn't fail others
            }
            serve_client(client_fd);
        }
    }

    void Server::serve_client(int client_fd) {
        RespParser parser;
        std::string out;
        char buf[16384]; 

        // Handle complete commands now, keep rest buffered
        while (true) {
            ssize_t n = read(client_fd, buf, sizeof(buf));
            if (n == -1) {
                if (errno == EINTR) { // Interrupted by a signal before any data moved
                    continue;
                }
                perror("read");
                break;
            }
            if (n == 0) {
                break;
            }

            parser.feed(std::string_view(buf, static_cast<std::size_t>(n)));
            bool should_close = false;
            while (true) {
                ParseResult res = parser.next();
                if (auto* cmd = std::get_if<Command>(&res)) {
                    handle_command(*cmd, out);
                } else if (auto* err = std::get_if<ParseError>(&res)) {
                    write_error(out, "ERR " + err->message);
                    should_close = true;
                    break;
                } else {
                    break;
                }
            }
            
            std::size_t sent = 0;
            while (sent < out.size()) {
                ssize_t written = send(client_fd, out.data() + sent, out.size() - sent, MSG_NOSIGNAL);
                if (written == -1) {
                    if (errno == EINTR) {
                        continue;
                    }
                    std::perror("send");
                    should_close = true;
                    break;
                }
                sent += static_cast<std::size_t>(written);
            }
            out.clear();

            if (should_close) {
                break;
            }
        }
        close(client_fd);
    }
}
