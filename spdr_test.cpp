// srpc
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

#include <srpc.h>

#include <condition_variable>
#include <deque>
#include <future>
#include <mutex>
#include <stdexcept>
#include <tinyformat.h>
#include <gtest/gtest.h>

enum class MessageID
{
    HELLO,
    ADD,
    DOIT
};

template <>
struct srpc::protocol_traits<MessageID>
{
    static constexpr uint16_t protocol_id       = 0x5352;
    static constexpr uint16_t protocol_version  = 2u;
    static constexpr uint32_t max_bytes         = srpc::DEFAULT_MAX_BYTES;
};

template <>
struct srpc::message_traits<MessageID::HELLO>
    : srpc::signature<std::string, std::string> {
};

template <>
struct srpc::message_traits<MessageID::ADD>
    : srpc::signature<int32_t, int32_t, int32_t> {
};

template <>
struct srpc::message_traits<MessageID::DOIT>
    : srpc::signature<void> {
};


class test_channel : public srpc::input_channel, public srpc::output_channel
{
public:
    void read(char* data, size_t size) override
    {
        auto lock = std::unique_lock(mutex_);
        cv_.wait(lock, [this, size] {
            return closed_ || buffer_.size() >= size;
        });

        if (buffer_.size() < size)
        {
            throw std::runtime_error("test_channel closed");
        }

        for (size_t i = 0; i < size; ++i)
        {
            data[i] = buffer_.front();
            buffer_.pop_front();
        }
    }

    void write(const char* data, size_t size) override
    {
        {
            auto lock = std::lock_guard(mutex_);
            if (closed_)
            {
                throw std::runtime_error("test_channel closed");
            }

            for (size_t i = 0; i < size; ++i)
            {
                buffer_.push_back(data[i]);
            }
        }

        cv_.notify_all();
    }

    void flush() override {}

    bool good() const override
    {
        auto lock = std::lock_guard(mutex_);
        return !closed_ || !buffer_.empty();
    }

    void close()
    {
        {
            auto lock = std::lock_guard(mutex_);
            closed_ = true;
        }

        cv_.notify_all();
    }

private:
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<char> buffer_;
    bool closed_ = false;
};

TEST(srpc, hello)
{
    using enum MessageID;

    auto upstream   = test_channel{};
    auto downstream = test_channel{};

    auto server = srpc::server<MessageID>(upstream, downstream);
    server.handle<HELLO>([] (std::string name) {
        return tfm::format("Hello %s!", name);
    });
    auto f = std::async(std::launch::async, [&] () {
        server.once();
    });

    auto client = srpc::client<MessageID>(upstream, downstream);
    auto r = client.call<HELLO>("World");
    EXPECT_EQ(r, "Hello World!");

    f.get();
    upstream.close();
    downstream.close();
}

TEST(srpc, add)
{
    using enum MessageID;

    auto upstream = test_channel{};
    auto downstream = test_channel{};

    auto server = srpc::server<MessageID>(upstream, downstream);
    server.handle<ADD>([](int32_t a, int32_t b) {
        return a + b;
    });
    auto f = std::async(std::launch::async, [&]() {
        server.once();
    });

    auto client = srpc::client<MessageID>(upstream, downstream);
    auto r = client.call<ADD>(2, 4);
    EXPECT_EQ(r, 6);

    f.get();
    upstream.close();
    downstream.close();
}

TEST(srpc, void_function)
{
    using enum MessageID;

    auto upstream = test_channel{};
    auto downstream = test_channel{};

    auto server = srpc::server<MessageID>(upstream, downstream);
    auto count = std::atomic<unsigned int>(0u);
    server.handle<DOIT>([&]() {
        count++;
    });
    auto f = std::async(std::launch::async, [&]() {
        server.once();
    });

    auto client = srpc::client<MessageID>(upstream, downstream);
    client.call<DOIT>();
    EXPECT_EQ(count, 1u);

    f.get();
    upstream.close();
    downstream.close();
}

TEST(srpc, not_implemented)
{
    using enum MessageID;

    auto upstream = test_channel{};
    auto downstream = test_channel{};

    auto server = srpc::server<MessageID>(upstream, downstream);

    auto f = std::async(std::launch::async, [&]() {
        server.once();
    });

    auto client = srpc::client<MessageID>(upstream, downstream);
    EXPECT_THROW(client.call<ADD>(2, 4), std::runtime_error);
    EXPECT_THROW(f.get(), std::runtime_error);

    upstream.close();
    downstream.close();
}

TEST(srpc, default_exception_invalid_argument)
{
    using enum MessageID;

    auto upstream = test_channel{};
    auto downstream = test_channel{};

    auto server = srpc::server<MessageID>(upstream, downstream);
    server.handle<DOIT>([] {
        throw std::invalid_argument("bad argument");
    });

    auto f = std::async(std::launch::async, [&]() {
        server.once();
    });

    auto client = srpc::client<MessageID>(upstream, downstream);
    try
    {
        client.call<DOIT>();
        FAIL();
    }
    catch (const std::invalid_argument& ex)
    {
        EXPECT_EQ(std::string(ex.what()), "bad argument");
    }
    catch (...)
    {
        FAIL();
    }

    f.get();
    upstream.close();
    downstream.close();
}

TEST(srpc, default_exception_non_std_fallback)
{
    using enum MessageID;

    auto upstream = test_channel{};
    auto downstream = test_channel{};

    auto server = srpc::server<MessageID>(upstream, downstream);
    server.handle<DOIT>([] {
        throw 42;
    });

    auto f = std::async(std::launch::async, [&]() {
        server.once();
    });

    auto client = srpc::client<MessageID>(upstream, downstream);
    try
    {
        client.call<DOIT>();
        FAIL();
    }
    catch (const std::runtime_error& ex)
    {
        EXPECT_EQ(std::string(ex.what()), "srpc unknown server exception");
    }
    catch (...)
    {
        FAIL();
    }

    f.get();
    upstream.close();
    downstream.close();
}

TEST(srpc, handle_exception_null)
{
    auto upstream = test_channel{};
    auto downstream = test_channel{};

    auto server = srpc::server<MessageID>(upstream, downstream);
    EXPECT_THROW(server.handle_exception(nullptr), std::invalid_argument);

    auto client = srpc::client<MessageID>(upstream, downstream);
    EXPECT_THROW(client.handle_exception(nullptr), std::invalid_argument);

    upstream.close();
    downstream.close();
}

enum class OldMessageID
{
    DOIT
};

template <>
struct srpc::protocol_traits<OldMessageID>
{
    static constexpr uint16_t protocol_id      = 0x5352;
    static constexpr uint16_t protocol_version = 1u;
    static constexpr uint32_t max_bytes        = srpc::DEFAULT_MAX_BYTES;
};

template <>
struct srpc::message_traits<OldMessageID::DOIT>
    : srpc::signature<void> {
};

TEST(srpc, old_version)
{
    using enum MessageID;

    auto upstream = test_channel{};
    auto downstream = test_channel{};

    auto server = srpc::server<OldMessageID>(upstream, downstream);
    auto f = std::async(std::launch::async, [&]() {
        server.once();
    });

    auto bad_protocol_version = static_cast<uint16_t>(srpc::protocol_traits<MessageID>::protocol_version + 1u);
    auto client = srpc::client<MessageID>(upstream, downstream);
    EXPECT_THROW(client.call<DOIT>(), std::runtime_error);
    EXPECT_THROW(f.get(), std::runtime_error);

    upstream.close();
    downstream.close();
}

enum class DifferentMessageID
{
    WOWO
};

template <>
struct srpc::protocol_traits<DifferentMessageID>
{
    static constexpr uint16_t protocol_id      = 0x4242;
    static constexpr uint16_t protocol_version = 2u;
    static constexpr uint32_t max_bytes        = srpc::DEFAULT_MAX_BYTES;
};

template <>
struct srpc::message_traits<DifferentMessageID::WOWO>
: srpc::signature<void> {};

enum class MiniMessageID
{
    STRING_PAYLOAD,
    VECTOR_PAYLOAD
};

template <>
struct srpc::protocol_traits<MiniMessageID>
{
    static constexpr uint16_t protocol_id      = 0x5352;
    static constexpr uint16_t protocol_version = 2u;
    static constexpr uint32_t max_bytes        = 4u;
};

template <>
struct srpc::message_traits<MiniMessageID::STRING_PAYLOAD>
: srpc::signature<void, std::string> {};

template <>
struct srpc::message_traits<MiniMessageID::VECTOR_PAYLOAD>
: srpc::signature<void, std::vector<int32_t>> {};

TEST(srpc, different_protocol)
{
    using enum MessageID;
    using enum DifferentMessageID;

    auto upstream = test_channel{};
    auto downstream = test_channel{};

    auto server = srpc::server<MessageID>(upstream, downstream);
    auto f = std::async(std::launch::async, [&]() {
        server.once();
    });

    auto client = srpc::client<DifferentMessageID>(upstream, downstream);
    EXPECT_THROW(client.call<WOWO>(), std::runtime_error);
    EXPECT_THROW(f.get(), std::runtime_error);

    upstream.close();
    downstream.close();
}

TEST(srpc, mini_string_limit_violation)
{
    using enum MiniMessageID;

    auto upstream = test_channel{};
    auto downstream = test_channel{};

    auto client = srpc::client<MiniMessageID>(upstream, downstream);
    EXPECT_THROW(client.call<STRING_PAYLOAD>("12345"), std::runtime_error);

    upstream.close();
    downstream.close();
}

TEST(srpc, mini_vector_limit_violation)
{
    using enum MiniMessageID;

    auto upstream = test_channel{};
    auto downstream = test_channel{};

    auto client = srpc::client<MiniMessageID>(upstream, downstream);
    EXPECT_THROW(client.call<VECTOR_PAYLOAD>(std::vector<int32_t>{ 1, 2, 3 }), std::runtime_error);

    upstream.close();
    downstream.close();
}

TEST(srpc, mini_string_limit_inbound_violation)
{
    using enum MiniMessageID;

    auto upstream = test_channel{};
    auto downstream = test_channel{};

    auto server = srpc::server<MiniMessageID>(upstream, downstream);
    server.handle<STRING_PAYLOAD>([](std::string) {
    });

    constexpr auto max_bytes = srpc::protocol_traits<MiniMessageID>::max_bytes;

    srpc::pack(upstream, srpc::protocol_traits<MiniMessageID>::protocol_id,      max_bytes);
    srpc::pack(upstream, srpc::protocol_traits<MiniMessageID>::protocol_version, max_bytes);
    srpc::pack(upstream, STRING_PAYLOAD, max_bytes);
    srpc::pack(upstream, static_cast<uint32_t>(max_bytes + 1u), max_bytes);

    EXPECT_THROW(server.once(), std::runtime_error);

    upstream.close();
    downstream.close();
}

TEST(srpc, mini_string_limit_inbound_violation_handler)
{
    using enum MiniMessageID;

    auto upstream = test_channel{};
    auto downstream = test_channel{};

    auto server = srpc::server<MiniMessageID>(upstream, downstream);
    auto count   = 0u;
    auto code    = srpc::status::SUCCESS;
    auto message = std::string{};
    server.handle_error([&](srpc::status c, const std::string& m) {
        count++;
        code = c;
        message = m;
    });

    server.handle<STRING_PAYLOAD>([](std::string) {
    });

    constexpr auto max_bytes = srpc::protocol_traits<MiniMessageID>::max_bytes;

    srpc::pack(upstream, srpc::protocol_traits<MiniMessageID>::protocol_id, max_bytes);
    srpc::pack(upstream, srpc::protocol_traits<MiniMessageID>::protocol_version, max_bytes);
    srpc::pack(upstream, STRING_PAYLOAD, max_bytes);
    srpc::pack(upstream, static_cast<uint32_t>(max_bytes + 1u), max_bytes);

    EXPECT_NO_THROW(server.once());
    EXPECT_EQ(count, 1u);
    EXPECT_EQ(code, srpc::status::EXCEPTION);
    EXPECT_EQ(message, "srpc string payload too large");

    upstream.close();
    downstream.close();
}

TEST(srpc, mini_vector_limit_inbound_violation)
{
    using enum MiniMessageID;

    auto upstream = test_channel{};
    auto downstream = test_channel{};

    auto server = srpc::server<MiniMessageID>(upstream, downstream);
    server.handle<VECTOR_PAYLOAD>([](std::vector<int32_t>) {});

    constexpr auto max_bytes = srpc::protocol_traits<MiniMessageID>::max_bytes;

    srpc::pack(upstream, srpc::protocol_traits<MiniMessageID>::protocol_id, max_bytes);
    srpc::pack(upstream, srpc::protocol_traits<MiniMessageID>::protocol_version, max_bytes);
    srpc::pack(upstream, VECTOR_PAYLOAD, max_bytes);
    srpc::pack(upstream, static_cast<uint32_t>(max_bytes + 1u), max_bytes);

    EXPECT_THROW(server.once(), std::runtime_error);

    upstream.close();
    downstream.close();
}
