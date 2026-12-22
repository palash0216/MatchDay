#include "StubHttpServer.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <stdexcept>

namespace matchday::importer::testing {

// The socket API predates C++: it needs reinterpret_cast (sockaddr_in -> sockaddr) and
// pointer arithmetic on buffers. Acceptable in a test helper; not in src/.
// NOLINTBEGIN(cppcoreguidelines-pro-*)

namespace {

const char* reasonPhrase(int status) {
    switch (status) {
        case 200:
            return "OK";
        case 301:
            return "Moved Permanently";
        case 404:
            return "Not Found";
        case 429:
            return "Too Many Requests";
        case 500:
            return "Internal Server Error";
        case 503:
            return "Service Unavailable";
        default:
            return "Status";
    }
}

void sendAll(int fd, const std::string& data) {
    std::size_t sent = 0;
    while (sent < data.size()) {
        // MSG_NOSIGNAL: if the client already gave up (timeout), writing must not
        // kill the whole test process with SIGPIPE
        const auto n = ::send(fd, data.data() + sent, data.size() - sent, MSG_NOSIGNAL);
        if (n <= 0) {
            return;
        }
        sent += static_cast<std::size_t>(n);
    }
}

}  // namespace

StubHttpServer::StubHttpServer() : listenFd_(::socket(AF_INET, SOCK_STREAM, 0)) {
    if (listenFd_ < 0) {
        throw std::runtime_error("socket() failed");
    }
    const int yes = 1;
    ::setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;  // let the kernel pick a free port
    if (::bind(listenFd_, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0 ||
        ::listen(listenFd_, 16) != 0) {
        ::close(listenFd_);
        throw std::runtime_error("bind/listen failed");
    }
    socklen_t length = sizeof address;
    ::getsockname(listenFd_, reinterpret_cast<sockaddr*>(&address), &length);
    port_ = ntohs(address.sin_port);
    acceptThread_ = std::thread([this] { acceptLoop(); });
}

StubHttpServer::~StubHttpServer() {
    stopping_ = true;
    acceptThread_.join();
    for (auto& worker : workers_) {
        worker.join();
    }
    ::close(listenFd_);
}

void StubHttpServer::enqueue(StubResponse response) {
    const std::scoped_lock lock(mutex_);
    responses_.push_back(std::move(response));
}

std::string StubHttpServer::baseUrl() const {
    return "http://127.0.0.1:" + std::to_string(port_);
}

std::size_t StubHttpServer::requestCount() const {
    const std::scoped_lock lock(mutex_);
    return requests_.size();
}

std::vector<std::string> StubHttpServer::requests() const {
    const std::scoped_lock lock(mutex_);
    return requests_;
}

void StubHttpServer::acceptLoop() {
    while (!stopping_) {
        pollfd waiting{.fd = listenFd_, .events = POLLIN, .revents = 0};
        if (::poll(&waiting, 1, 20) <= 0) {
            continue;  // check stopping_ every 20 ms
        }
        const int fd = ::accept(listenFd_, nullptr, nullptr);
        if (fd >= 0) {
            const std::scoped_lock lock(mutex_);
            workers_.emplace_back([this, fd] { handle(fd); });
        }
    }
}

void StubHttpServer::handle(int fd) {
    std::string head;
    std::array<char, 4096> buffer{};
    while (head.find("\r\n\r\n") == std::string::npos && head.size() < std::size_t{64} * 1024) {
        const auto n = ::recv(fd, buffer.data(), buffer.size(), 0);
        if (n <= 0) {
            ::close(fd);
            return;
        }
        head.append(buffer.data(), static_cast<std::size_t>(n));
    }

    StubResponse response{.status = 500, .body = "no scripted response left"};
    {
        const std::scoped_lock lock(mutex_);
        requests_.push_back(head);
        if (!responses_.empty()) {
            response = std::move(responses_.front());
            responses_.pop_front();
        }
    }

    // Sleep in small steps, so a stopping server does not hang on a long delay
    for (auto waited = std::chrono::milliseconds{0}; waited < response.delay && !stopping_;
         waited += std::chrono::milliseconds{10}) {
        std::this_thread::sleep_for(std::chrono::milliseconds{10});
    }

    std::string out = "HTTP/1.1 " + std::to_string(response.status) + " " +
                      reasonPhrase(response.status) + "\r\n";
    for (const auto& [name, value] : response.headers) {
        out.append(name).append(": ").append(value).append("\r\n");
    }
    out +=
        "Content-Length: " + std::to_string(response.body.size()) + "\r\nConnection: close\r\n\r\n";
    out += response.body;
    sendAll(fd, response.raw.empty() ? out : response.raw);
    ::close(fd);
}

// NOLINTEND(cppcoreguidelines-pro-*)

}  // namespace matchday::importer::testing
