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

#include <srpc_net.h>

#include <cstdint>
#include <future>
#include <string>
#include <gtest/gtest.h>

enum class NetMessageID
{
    HELLO
};

template <>
struct srpc::protocol_traits<NetMessageID>
{
    static constexpr uint16_t protocol_id      = 0x4E54;
    static constexpr uint16_t protocol_version = 1u;
    static constexpr uint32_t max_bytes        = srpc::DEFAULT_MAX_BYTES;
};

template <>
struct srpc::message_traits<NetMessageID::HELLO>
: srpc::signature<std::string, std::string> {};

TEST(spdr_net, tcp_channel_rpc)
{
    using enum NetMessageID;

    auto listener = srpc::tcp_listener(0);
    auto port = listener.port();

    auto server_task = std::async(std::launch::async, [&] {
        auto server_channel = listener.accept();
        auto server = srpc::server<NetMessageID>(server_channel, server_channel);
        server.handle<HELLO>([] (std::string name) {
            return "Hello " + name + "!";
        });
        server.once();
    });

    auto client_channel = srpc::tcp_channel("127.0.0.1", port);
    auto client = srpc::client<NetMessageID>(client_channel, client_channel);

    EXPECT_EQ(client.call<HELLO>("TCP"), "Hello TCP!");

    client_channel.close();
    server_task.get();
}
