#include "server.h"
#include "commands.h"
#include "resp_parser.h"
#include "resp_writer.h"
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
#include <cerrno>
#include <cstdlib>
#include <string>
#include <cstdio>
#include <variant>
#include <string_view>
#include <sys/epoll.h>
#include <fcntl.h>
#include <chrono>

namespace kv {
    namespace {
        bool set_nonblocking(int fd) {
            int flags = fcntl(fd, F_GETFL, 0);
            if (flags == -1) {
                return false;
            }
            return fcntl(fd, F_SETFL, flags | O_NONBLOCK) != -1;
        }

        // current Unix time in ms
        std::int64_t unix_time_ms() {
            using namespace std::chrono;
            return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
        }
    }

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

        if (!set_nonblocking(listen_fd_)) {
            perror("fcntl");
            std::exit(EXIT_FAILURE);
        }

        epoll_fd_ = epoll_create1(0);
        if (epoll_fd_ == -1) {
            perror("epoll_create1");
            std::exit(EXIT_FAILURE);
        }

        // Watch listen_fd_ for "readable", meaning a new connection is waiting
        epoll_event ev{};
        ev.events = EPOLLIN;
        ev.data.fd = listen_fd_;
        if (epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, listen_fd_, &ev) == -1) {
            perror("epoll_ctl");
            std::exit(EXIT_FAILURE);
        }
    }

    Server::~Server() {
        if (listen_fd_ != -1) {
            close(listen_fd_);
        }

        for (const auto& [fd, client] : clients_) {
            close(fd);
        }

        if (epoll_fd_ != -1) {
            close(epoll_fd_);
        }     
    }

    void Server::run() {
        constexpr int kMaxEvents = 64;
        epoll_event events[kMaxEvents]; 
        auto last_sweep = std::chrono::steady_clock::now();

        while (true) {
            int n = epoll_wait(epoll_fd_, events, kMaxEvents, 100);
            if (n == -1) {
                if (errno == EINTR) {
                    continue;
                }
                perror("epoll_wait");
                break;
            }
            for (int i = 0; i < n; ++i) {
                int fd = events[i].data.fd;
                if (fd == listen_fd_) {
                    handle_accept();
                }
                else {
                    std::uint32_t flags = events[i].events;
                    if (flags & (EPOLLERR | EPOLLHUP)) {
                        close_client(fd);
                        continue;
                    }
                    if (flags & EPOLLIN) {
                        handle_read(fd);
                    }
                    if ((flags & EPOLLOUT) && clients_.count(fd)) {
                        handle_write(fd);
                    }
                }
            }

            // Clear keys 10 times a second
            const auto now = std::chrono::steady_clock::now();
            if (now - last_sweep >= std::chrono::milliseconds(100)) {
                db_.set_time(unix_time_ms());
                db_.sweep_expired(1000);
                last_sweep = now;
            }
        }
    }

    void Server::close_client(int client_fd) {
        epoll_ctl(epoll_fd_, EPOLL_CTL_DEL, client_fd, nullptr);
        close(client_fd);
        clients_.erase(client_fd);
    }

    void Server::handle_accept() {
        while (true) {
            int client_fd = accept(listen_fd_, nullptr, nullptr);
            if (client_fd == -1) {
                if (errno == EAGAIN || errno == EWOULDBLOCK) { // no waiting, exit
                    break;
                }
                if (errno == EINTR) { 
                    continue;
                }
                perror("accept"); // real error
                break;
            }
            if (!set_nonblocking(client_fd)) { // skip this client
                perror("fcntl");
                close(client_fd);
                continue;
            }

            // Register client
            epoll_event ev{};
            ev.events = EPOLLIN;
            ev.data.fd = client_fd;
            if (epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, client_fd, &ev) == -1) {
                perror("epoll_ctl");
                close(client_fd);
                continue;
            }
            clients_.try_emplace(client_fd); // New client with empty parser and buffer
        }
    }

    void Server::handle_read(int client_fd) {
        Client& client = clients_.at(client_fd);
        if (client.should_close) {
            return; // Already sent a protocol error
        }
        char buf[16384]; // Same as Redis
        ssize_t n = read(client_fd, buf, sizeof(buf));
        if (n == -1) {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
                return; // Nothing to read
            }
            perror("read");
            close_client(client_fd);
            return;
        }
        if (n == 0) {
            close_client(client_fd); // client disconnect
            return;
        }

        client.parser.feed(std::string_view(buf, static_cast<std::size_t>(n)));

        // Handle commands
        while (true) {
            ParseResult res = client.parser.next();
            if (auto* cmd = std::get_if<Command>(&res)) {
                db_.set_time(unix_time_ms());
                handle_command(*cmd, db_, client.out);
            } else if (auto* err = std::get_if<ParseError>(&res)) {
                // reply with error then close
                write_error(client.out, "ERR " + err->message);
                client.should_close = true;
                break;
            } else {
                break; // need more bytes
            }
        }

        handle_write(client_fd); 
    }

    void Server::handle_write(int client_fd) {
        Client& client = clients_.at(client_fd);

        while (client.out_sent < client.out.size()) {
            ssize_t written = send(client_fd, client.out.data() + client.out_sent, 
                                    client.out.size() - client.out_sent, MSG_NOSIGNAL);
            if (written == -1) {
                if (errno == EINTR) {
                    continue;
                }
                if (errno == EAGAIN || errno == EWOULDBLOCK) { // socket buffer full
                    epoll_event ev{};
                    ev.events = client.should_close ? EPOLLOUT : (EPOLLIN | EPOLLOUT);
                    ev.data.fd = client_fd;
                    if (epoll_ctl(epoll_fd_, EPOLL_CTL_MOD, client_fd, &ev) == -1) {
                        perror("epoll_ctl");
                        close_client(client_fd);
                    }
                    return;
                }
                perror("send"); // client disconnected
                close_client(client_fd);
                return;
            }
            client.out_sent += static_cast<std::size_t>(written);
        }

        // everything sent
        client.out.clear();
        client.out_sent = 0;

        if (client.should_close) {
            close_client(client_fd);
            return;
        }

        // Watch for input
        epoll_event ev{};
        ev.events = EPOLLIN;
        ev.data.fd = client_fd;
        if (epoll_ctl(epoll_fd_, EPOLL_CTL_MOD, client_fd, &ev) == -1) {
            perror("epoll_ctl");
            close_client(client_fd);
        }
    }
}
