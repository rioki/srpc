// srpc - simple rempte procedure calls
// Copyright 2011-2026 Sean Farrell
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files(the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions :
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#pragma once

#include <srpc.h>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

namespace srpc
{
    namespace detail
    {
        inline std::system_error net_error(const char* message)
        {
            return std::system_error(errno, std::generic_category(), message);
        }

        inline void close_socket(int fd) noexcept
        {
            if (fd >= 0)
            {
                static_cast<void>(::close(fd));
            }
        }

        class addrinfo_list
        {
        public:
            addrinfo_list(std::string_view host, uint16_t port, const addrinfo& hints)
            {
                auto host_string = std::string(host);
                auto port_string = std::to_string(port);

                auto rc = ::getaddrinfo(host_string.c_str(), port_string.c_str(), &hints, &info_);
                if (rc != 0)
                {
                    throw std::runtime_error(std::string("getaddrinfo failed: ") + ::gai_strerror(rc));
                }
            }

            ~addrinfo_list()
            {
                if (info_ != nullptr)
                {
                    ::freeaddrinfo(info_);
                }
            }

            addrinfo_list(const addrinfo_list&) = delete;
            addrinfo_list& operator=(const addrinfo_list&) = delete;

            addrinfo* get() const noexcept
            {
                return info_;
            }

        private:
            addrinfo* info_ = nullptr;
        };
    }

    //! TCP-backed SRPC byte channel using Berkeley sockets.
    class tcp_channel : public input_channel, public output_channel
    {
    public:
        tcp_channel() = default;

        //! Connects to a TCP server.
        explicit tcp_channel(std::string_view host, uint16_t port)
        : fd_(connect_socket(host, port)) {}

        explicit tcp_channel(int fd)
        : fd_(fd)
        {
            if (fd_ < 0)
            {
                throw std::invalid_argument("tcp_channel socket is invalid");
            }
        }

        ~tcp_channel() override
        {
            close();
        }

        tcp_channel(tcp_channel&& other) noexcept
        : fd_(std::exchange(other.fd_, -1)) {}

        tcp_channel& operator=(tcp_channel&& other) noexcept
        {
            if (this != &other)
            {
                close();
                fd_ = std::exchange(other.fd_, -1);
            }
            return *this;
        }

        void read(char* data, size_t size) override
        {
            auto done = size_t{0};
            while (done < size)
            {
                auto rc = ::recv(fd_, data + done, size - done, 0);
                if (rc == 0)
                {
                    close();
                    throw std::runtime_error("tcp_channel closed");
                }
                if (rc < 0)
                {
                    if (errno == EINTR)
                    {
                        continue;
                    }
                    auto error = detail::net_error("tcp_channel read failed");
                    close();
                    throw error;
                }
                done += static_cast<size_t>(rc);
            }
        }

        void write(const char* data, size_t size) override
        {
            auto done = size_t{0};
            while (done < size)
            {
#ifdef MSG_NOSIGNAL
                auto flags = MSG_NOSIGNAL;
#else
                auto flags = 0;
#endif
                auto rc = ::send(fd_, data + done, size - done, flags);
                if (rc == 0)
                {
                    close();
                    throw std::runtime_error("tcp_channel closed");
                }
                if (rc < 0)
                {
                    if (errno == EINTR)
                    {
                        continue;
                    }
                    auto error = detail::net_error("tcp_channel write failed");
                    close();
                    throw error;
                }
                done += static_cast<size_t>(rc);
            }
        }

        void flush() override {}

        bool good() const override
        {
            return fd_ >= 0;
        }

        void close() noexcept
        {
            detail::close_socket(std::exchange(fd_, -1));
        }

        int native_handle() const noexcept
        {
            return fd_;
        }

    private:
        static int connect_socket(std::string_view host, uint16_t port)
        {
            auto hints = addrinfo{};
            hints.ai_family   = AF_UNSPEC;
            hints.ai_socktype = SOCK_STREAM;

            auto addresses = detail::addrinfo_list(host, port, hints);
            auto last_errno = int{0};

            for (auto ai = addresses.get(); ai != nullptr; ai = ai->ai_next)
            {
                auto fd = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
                if (fd < 0)
                {
                    last_errno = errno;
                    continue;
                }

                if (::connect(fd, ai->ai_addr, ai->ai_addrlen) == 0)
                {
                    return fd;
                }

                last_errno = errno;
                detail::close_socket(fd);
            }

            errno = last_errno;
            throw detail::net_error("tcp_channel connect failed");
        }

        int fd_ = -1;

        tcp_channel(const tcp_channel&) = delete;
        tcp_channel& operator=(const tcp_channel&) = delete;
    };

    //! Listening TCP socket that accepts tcp_channel connections.
    class tcp_listener
    {
    public:
        explicit tcp_listener(uint16_t port, std::string_view host = "127.0.0.1", int backlog = SOMAXCONN)
        : fd_(listen_socket(host, port, backlog)) {}

        ~tcp_listener()
        {
            close();
        }

        tcp_listener(tcp_listener&& other) noexcept
        : fd_(std::exchange(other.fd_, -1)) {}

        tcp_listener& operator=(tcp_listener&& other) noexcept
        {
            if (this != &other)
            {
                close();
                fd_ = std::exchange(other.fd_, -1);
            }
            return *this;
        }

        tcp_channel accept()
        {
            for (;;)
            {
                auto fd = ::accept(fd_, nullptr, nullptr);
                if (fd >= 0)
                {
                    return tcp_channel(fd);
                }
                if (errno != EINTR)
                {
                    throw detail::net_error("tcp_listener accept failed");
                }
            }
        }

        uint16_t port() const
        {
            auto addr = sockaddr_storage{};
            auto len = static_cast<socklen_t>(sizeof(addr));
            if (::getsockname(fd_, reinterpret_cast<sockaddr*>(&addr), &len) != 0)
            {
                throw detail::net_error("tcp_listener getsockname failed");
            }

            if (addr.ss_family == AF_INET)
            {
                auto* in = reinterpret_cast<const sockaddr_in*>(&addr);
                return ntohs(in->sin_port);
            }
            if (addr.ss_family == AF_INET6)
            {
                auto* in6 = reinterpret_cast<const sockaddr_in6*>(&addr);
                return ntohs(in6->sin6_port);
            }
            throw std::runtime_error("tcp_listener address family is unsupported");
        }

        void close() noexcept
        {
            detail::close_socket(std::exchange(fd_, -1));
        }

        int native_handle() const noexcept
        {
            return fd_;
        }

    private:
        static int listen_socket(std::string_view host, uint16_t port, int backlog)
        {
            auto hints = addrinfo{};
            hints.ai_family   = AF_UNSPEC;
            hints.ai_socktype = SOCK_STREAM;
            hints.ai_flags    = AI_PASSIVE;

            auto addresses = detail::addrinfo_list(host, port, hints);
            auto last_errno = int{0};

            for (auto ai = addresses.get(); ai != nullptr; ai = ai->ai_next)
            {
                auto fd = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
                if (fd < 0)
                {
                    last_errno = errno;
                    continue;
                }

                auto reuse = int{1};
                static_cast<void>(::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)));

                if (::bind(fd, ai->ai_addr, ai->ai_addrlen) == 0 && ::listen(fd, backlog) == 0)
                {
                    return fd;
                }

                last_errno = errno;
                detail::close_socket(fd);
            }

            errno = last_errno;
            throw detail::net_error("tcp_listener listen failed");
        }

        int fd_ = -1;

        tcp_listener(const tcp_listener&) = delete;
        tcp_listener& operator=(const tcp_listener&) = delete;
    };
}
