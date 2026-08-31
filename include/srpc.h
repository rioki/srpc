// srpc - simple remote procedure calls
// Copyright 2011-2023 Sean Farrell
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

#include <array>
#include <bit>
#include <cassert>
#include <cwchar>
#include <cstdint>
#include <cstring>
#include <exception>
#include <functional>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>
#include <unordered_map>
#include <variant>

namespace srpc
{
    //! Default maximum serialized payload size in bytes per element.
    inline constexpr uint32_t DEFAULT_MAX_BYTES = 16u * 1024u * 1024u;

    //! Message-specific traits specialization point.
    //!
    //! Specialize this template for each message id and derive the
    //! specialization from srpc::signature.
    template <auto>
    struct message_traits;

    //! Protocol-specific traits specialization point.
    //!
    //! Specialize this for each message enum used with client/server.
    //! Expected members:
    //! - static constexpr uint16_t protocol_id
    //! - static constexpr uint16_t protocol_version
    //! - static constexpr uint32_t max_bytes
    template <typename Enum>
    struct protocol_traits;

    //! Compile-time RPC signature descriptor.
    //!
    //! @tparam R Function result type.
    //! @tparam Args Function argument types.
    template <typename R, typename... Args>
    struct signature
    {
        using result = R;
        using args = std::tuple<Args...>;
    };

    //! Abstract input byte channel
    class input_channel
    {
    public:
        virtual ~input_channel() = default;

        //! Reads exactly size bytes into data.
        //! @param data Destination buffer.
        //! @param size Number of bytes.
        virtual void read(char* data, size_t size) = 0;

        //! Reports whether receive loops should continue processing.
        //! @return true while the channel is still usable.
        virtual bool good() const = 0;
    };

    //! Abstract output byte channel
    class output_channel
    {
    public:
        virtual ~output_channel() = default;

        //! Writes exactly size bytes from data.
        //! @param data Source buffer.
        //! @param size Number of bytes.
        virtual void write(const char* data, size_t size) = 0;

        //! Flushes pending writes to the underlying transport.
        virtual void flush() = 0;
    };

    //! input_channel adapter for std::istream.
    class istream_channel : public input_channel
    {
    public:
        //! Constructs an input channel view over an existing stream.
        //! @param stream Source stream.
        explicit istream_channel(std::istream& stream)
        : stream(stream) {}

        void read(char* data, size_t size) override
        {
            auto count = static_cast<std::streamsize>(size);
            stream.read(data, count);
            if (!stream)
            {
                throw std::runtime_error("srpc input_channel read failed");
            }
        }

        bool good() const override
        {
            return stream.good();
        }

    private:
        std::istream& stream;
    };

    //! output_channel adapter for std::ostream.
    class ostream_channel : public output_channel
    {
    public:
        //! Constructs an output channel view over an existing stream.
        //! @param stream Destination stream.
        explicit ostream_channel(std::ostream& stream)
        : stream(stream) {}

        void write(const char* data, size_t size) override
        {
            auto count = static_cast<std::streamsize>(size);
            stream.write(data, count);
            if (!stream)
            {
                throw std::runtime_error("srpc output_channel write failed");
            }
        }

        void flush() override
        {
            stream.flush();
            if (!stream)
            {
                throw std::runtime_error("srpc output_channel flush failed");
            }
        }

    private:
        std::ostream& stream;
    };

    template <typename T> requires std::is_integral_v<T>
    inline void encode(output_channel& channel, T value)
    {
        if constexpr (std::endian::native == std::endian::little)
        {
            channel.write(reinterpret_cast<const char*>(&value), sizeof(value));
        }
        else
        {
            using unsigned_t = std::make_unsigned_t<T>;
            auto raw = static_cast<unsigned_t>(value);

            auto bytes = std::array<uint8_t, sizeof(unsigned_t)>{};
            for (size_t i = 0; i < bytes.size(); ++i)
            {
                bytes[i] = static_cast<uint8_t>((raw >> (i * 8u)) & 0xFFu);
            }

            channel.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        }
    }

    template <typename T> requires std::is_integral_v<T>
    inline auto decode(input_channel& channel) -> T
    {
        if constexpr (std::endian::native == std::endian::little)
        {
            auto value = T{};
            channel.read(reinterpret_cast<char*>(&value), sizeof(value));
            return value;
        }
        else
        {
            using unsigned_t = std::make_unsigned_t<T>;
            auto bytes = std::array<uint8_t, sizeof(unsigned_t)>{};
            channel.read(reinterpret_cast<char*>(bytes.data()), bytes.size());

            auto raw = unsigned_t{};
            for (size_t i = 0; i < bytes.size(); ++i)
            {
                raw |= static_cast<unsigned_t>(bytes[i]) << (i * 8u);
            }

            return static_cast<T>(raw);
        }
    }

    inline void encode(output_channel& channel, float value)
    {
        static_assert(std::numeric_limits<float>::is_iec559, "srpc requires IEEE-754 float");
        encode(channel, std::bit_cast<uint32_t>(value));
    }

    inline auto decode_float(input_channel& channel) -> float
    {
        static_assert(std::numeric_limits<float>::is_iec559, "srpc requires IEEE-754 float");
        return std::bit_cast<float>(decode<uint32_t>(channel));
    }

    inline void encode(output_channel& channel, double value)
    {
        static_assert(std::numeric_limits<double>::is_iec559, "srpc requires IEEE-754 double");
        encode(channel, std::bit_cast<uint64_t>(value));
    }

    inline auto decode_double(input_channel& channel) -> double
    {
        static_assert(std::numeric_limits<double>::is_iec559, "srpc requires IEEE-754 double");
        return std::bit_cast<double>(decode<uint64_t>(channel));
    }

    inline
    void pack(output_channel& channel, bool value, uint32_t max_bytes)
    {
        auto encoded = static_cast<uint8_t>(value ? 1u : 0u);
        encode(channel, encoded);
    }

    inline
    void pack(output_channel& channel, int8_t value, uint32_t max_bytes)
    {
        encode(channel, value);
    }

    inline
    void pack(output_channel& channel, uint8_t value, uint32_t max_bytes)
    {
        encode(channel, value);
    }

    inline
    void pack(output_channel& channel, int16_t value, uint32_t max_bytes)
    {
        encode(channel, value);
    }

    inline
    void pack(output_channel& channel, uint16_t value, uint32_t max_bytes)
    {
        encode(channel, value);
    }

    inline
    void pack(output_channel& channel, int32_t value, uint32_t max_bytes)
    {
        encode(channel, value);
    }

    inline
    void pack(output_channel& channel, uint32_t value, uint32_t max_bytes)
    {
        encode(channel, value);
    }

    inline
    void pack(output_channel& channel, int64_t value, uint32_t max_bytes)
    {
        encode(channel, value);
    }

    inline
    void pack(output_channel& channel, uint64_t value, uint32_t max_bytes)
    {
        encode(channel, value);
    }

    template <typename T> requires std::is_enum_v<T>
    void pack(output_channel& channel, T value, uint32_t max_bytes)
    {
        using underlying_t = std::underlying_type_t<T>;
        pack(channel, static_cast<underlying_t>(value), max_bytes);
    }

    inline
    void pack(output_channel& channel, float value, uint32_t max_bytes)
    {
        encode(channel, value);
    }

    inline
    void pack(output_channel& channel, double value, uint32_t max_bytes)
    {
        encode(channel, value);
    }

    inline
    void pack(output_channel& channel, const char* value, uint32_t max_bytes)
    {
        if (value == nullptr)
        {
            throw std::runtime_error("srpc null string pointer");
        }

        auto size = static_cast<uint32_t>(std::strlen(value));
        if (size > max_bytes)
        {
            throw std::runtime_error("srpc string payload too large");
        }

        pack(channel, size, max_bytes);
        if (size != 0)
        {
            channel.write(value, size * sizeof(char));
        }
    }

    inline
    void pack(output_channel& channel, const wchar_t* value, uint32_t max_bytes)
    {
        if (value == nullptr)
        {
            throw std::runtime_error("srpc null string pointer");
        }

        auto size = static_cast<uint32_t>(std::wcslen(value));
        if (size > max_bytes / sizeof(wchar_t))
        {
            throw std::runtime_error("srpc string payload too large");
        }

        pack(channel, size, max_bytes);
        if (size != 0)
        {
            channel.write(reinterpret_cast<const char*>(value), size * sizeof(wchar_t));
        }
    }

    inline
    void pack(output_channel& channel, const std::string& value, uint32_t max_bytes)
    {
        auto size = static_cast<uint32_t>(value.size());
        if (size > max_bytes)
        {
            throw std::runtime_error("srpc string payload too large");
        }

        pack(channel, size, max_bytes);
        if (size != 0)
        {
            channel.write(value.data(), size * sizeof(char));
        }
    }

    inline
    void pack(output_channel& channel, const std::wstring& value, uint32_t max_bytes)
    {
        auto size = static_cast<uint32_t>(value.size());
        if (size > max_bytes / sizeof(wchar_t))
        {
            throw std::runtime_error("srpc string payload too large");
        }

        pack(channel, size, max_bytes);
        if (size != 0)
        {
            channel.write(reinterpret_cast<const char*>(value.data()), size * sizeof(wchar_t));
        }
    }

    template <typename... Tp>
    void pack(output_channel& channel, const std::tuple<Tp...>& t, uint32_t max_bytes)
    {
        std::apply(
            [&channel, max_bytes](const auto&... values)
            {
                (pack(channel, values, max_bytes), ...);
            },
            t
        );
    }

    inline
    void pack(output_channel&, const std::monostate&, uint32_t) {}

    template <typename... Tp>
    void pack(output_channel& channel, const std::variant<Tp...>& value, uint32_t max_bytes)
    {
        pack(channel, static_cast<uint32_t>(value.index()), max_bytes);
        std::visit([&channel, max_bytes] (const auto& active) {
            pack(channel, active, max_bytes);
        }, value);
    }

    template <typename T>
    void pack(output_channel& channel, const std::vector<T>& value, uint32_t max_bytes)
    {
        auto size = static_cast<uint32_t>(value.size());
        if (size > max_bytes / sizeof(typename std::vector<T>::value_type))
        {
            throw std::runtime_error("srpc vector payload too large");
        }

        pack(channel, size, max_bytes);
        for (unsigned int i = 0; i < value.size(); i++)
        {
            pack(channel, value[i], max_bytes);
        }
    }

    template <typename T>
    T unpack(input_channel& channel, uint32_t max_bytes);


    inline
    void unpack(input_channel& channel, bool& value, uint32_t max_bytes)
    {
        auto encoded = decode<uint8_t>(channel);
        if (encoded > 1u)
        {
            throw std::runtime_error("srpc invalid bool encoding");
        }

        value = (encoded != 0u);
    }

    inline
    void unpack(input_channel& channel, int8_t& value, uint32_t max_bytes)
    {
        value = decode<int8_t>(channel);
    }

    inline
    void unpack(input_channel& channel, uint8_t& value, uint32_t max_bytes)
    {
        value = decode<uint8_t>(channel);
    }

    inline
    void unpack(input_channel& channel, int16_t& value, uint32_t max_bytes)
    {
        value = decode<int16_t>(channel);
    }

    inline
    void unpack(input_channel& channel, uint16_t& value, uint32_t max_bytes)
    {
        value = decode<uint16_t>(channel);
    }

    inline
    void unpack(input_channel& channel, int32_t& value, uint32_t max_bytes)
    {
        value = decode<int32_t>(channel);
    }

    inline
    void unpack(input_channel& channel, uint32_t& value, uint32_t max_bytes)
    {
        value = decode<uint32_t>(channel);
    }

    inline
    void unpack(input_channel& channel, int64_t& value, uint32_t max_bytes)
    {
        value = decode<int64_t>(channel);
    }

    inline
    void unpack(input_channel& channel, uint64_t& value, uint32_t max_bytes)
    {
        value = decode<uint64_t>(channel);
    }

    template <typename T> requires std::is_enum_v<T>
    void unpack(input_channel& channel, T& value, uint32_t max_bytes)
    {
        using underlying_t = std::underlying_type_t<T>;

        auto raw = unpack<underlying_t>(channel, max_bytes);
        value = static_cast<T>(raw);
    }

    inline
    void unpack(input_channel& channel, float& value, uint32_t max_bytes)
    {
        value = decode_float(channel);
    }

    inline
    void unpack(input_channel& channel, double& value, uint32_t max_bytes)
    {
        value = decode_double(channel);
    }

    inline
    void unpack(input_channel& channel, std::string& value, uint32_t max_bytes)
    {
        auto size = unpack<uint32_t>(channel, max_bytes);
        if (size > max_bytes)
        {
            throw std::runtime_error("srpc string payload too large");
        }

        value.resize(size);
        if (size != 0)
        {
            channel.read(value.data(), size);
        }
    }

    inline
    void unpack(input_channel& channel, std::wstring& value, uint32_t max_bytes)
    {
        auto size = unpack<uint32_t>(channel, max_bytes);
        if (size > max_bytes / sizeof(wchar_t))
        {
            throw std::runtime_error("srpc string payload too large");
        }

        value.resize(size);
        if (size != 0)
        {
            channel.read(reinterpret_cast<char*>(value.data()), size * sizeof(wchar_t));
        }
    }

    template <typename... Tp>
    void unpack(input_channel& channel, std::tuple<Tp...>& t, uint32_t max_bytes)
    {
        std::apply([&channel, max_bytes](auto&... values) {
            (unpack(channel, values, max_bytes), ...); 
        }, t);
    }

    inline
    void unpack(input_channel&, std::monostate&, uint32_t max_bytes) {}

    template <size_t I = 0, typename... Tp>
    void unpack_variant_by_index(input_channel& channel, uint32_t index, std::variant<Tp...>& value, uint32_t max_bytes)
    {
        if constexpr (I < sizeof...(Tp))
        {
            if (index == I)
            {
                using active_t = std::variant_alternative_t<I, std::variant<Tp...>>;
                value = unpack<active_t>(channel, max_bytes);
                return;
            }

            unpack_variant_by_index<I + 1>(channel, index, value, max_bytes);
            return;
        }

        throw std::runtime_error("srpc invalid variant index");
    }

    template <typename... Tp>
    void unpack(input_channel& channel, std::variant<Tp...>& value, uint32_t max_bytes)
    {
        auto index = unpack<uint32_t>(channel, max_bytes);
        if (index >= sizeof...(Tp))
        {
            throw std::runtime_error("srpc invalid variant index");
        }

        unpack_variant_by_index(channel, index, value, max_bytes);
    }

    template <typename T>
    void unpack(input_channel& channel, std::vector<T>& value, uint32_t max_bytes)
    {
        auto size = unpack<uint32_t>(channel, max_bytes);
        if (size > max_bytes)
        {
            throw std::runtime_error("srpc vector payload too large");
        }

        value.resize(size);
        for (unsigned int i = 0; i < value.size(); i++)
        {
            unpack(channel, value[i], max_bytes);
        }
    }

    template <typename T>
    T unpack(input_channel& channel, uint32_t max_bytes)
    {
        auto value = T{};
        unpack(channel, value, max_bytes);
        return value;
    }

    enum status : uint8_t
    {
        SUCCESS,
        EXCEPTION,
        NOT_IMPLEMENTED,
        INVALID_PROTOCOL
    };

    enum class exception_id : uint16_t
    {
        RUNTIME_ERROR = 1u,
        LOGIC_ERROR,
        INVALID_ARGUMENT,
        DOMAIN_ERROR,
        LENGTH_ERROR,
        OUT_OF_RANGE,
        RANGE_ERROR,
        OVERFLOW_ERROR,
        UNDERFLOW_ERROR
    };

    inline
    void default_error_handler(status code, const std::string& message)
    {
        throw std::runtime_error(message);
    }

    inline
    void pack_default_exception(output_channel& channel, std::exception_ptr exception, uint32_t max_bytes)
    {
        using enum exception_id;
        try
        {
            std::rethrow_exception(exception);
        }
        catch (const std::invalid_argument& ex)
        {
            pack(channel, INVALID_ARGUMENT, max_bytes);
            pack(channel, ex.what(), max_bytes);
        }
        catch (const std::domain_error& ex)
        {
            pack(channel, DOMAIN_ERROR, max_bytes);
            pack(channel, ex.what(), max_bytes);
        }
        catch (const std::length_error& ex)
        {
            pack(channel, LENGTH_ERROR, max_bytes);
            pack(channel, ex.what(), max_bytes);
        }
        catch (const std::out_of_range& ex)
        {
            pack(channel, OUT_OF_RANGE, max_bytes);
            pack(channel, ex.what(), max_bytes);
        }
        catch (const std::overflow_error& ex)
        {
            pack(channel, OVERFLOW_ERROR, max_bytes);
            pack(channel, ex.what(), max_bytes);
        }
        catch (const std::underflow_error& ex)
        {
            pack(channel, UNDERFLOW_ERROR, max_bytes);
            pack(channel, ex.what(), max_bytes);
        }
        catch (const std::range_error& ex)
        {
            pack(channel, RANGE_ERROR, max_bytes);
            pack(channel, ex.what(), max_bytes);
        }
        catch (const std::logic_error& ex)
        {
            pack(channel, LOGIC_ERROR, max_bytes);
            pack(channel, ex.what(), max_bytes);
        }
        catch (const std::runtime_error& ex)
        {
            pack(channel, RUNTIME_ERROR, max_bytes);
            pack(channel, ex.what(), max_bytes);
        }
        catch (const std::exception& ex)
        {
            pack(channel, RUNTIME_ERROR, max_bytes);
            pack(channel, ex.what(), max_bytes);
        }
        catch (...)
        {
            pack(channel, RUNTIME_ERROR, max_bytes);
            pack(channel, "srpc unknown server exception", max_bytes);
        }
    }

    inline void unpack_default_exception_and_throw(input_channel& channel, uint32_t max_bytes)
    {
        using enum exception_id;

        auto code    = unpack<exception_id>(channel, max_bytes);
        auto message = unpack<std::string>(channel, max_bytes);

        switch (static_cast<exception_id>(code))
        {
            case INVALID_ARGUMENT:
                throw std::invalid_argument(message);
            case DOMAIN_ERROR:
                throw std::domain_error(message);
            case LENGTH_ERROR:
                throw std::length_error(message);
            case OUT_OF_RANGE:
                throw std::out_of_range(message);
            case OVERFLOW_ERROR:
                throw std::overflow_error(message);
            case UNDERFLOW_ERROR:
                throw std::underflow_error(message);
            case RANGE_ERROR:
                throw std::range_error(message);
            case LOGIC_ERROR:
                throw std::logic_error(message);
            case RUNTIME_ERROR:
                throw std::runtime_error(message);
            default:
                throw std::runtime_error(message);
        }
    }

    enum class handshake_state : uint8_t
    {
        PENDING,
        DONE,
        INVALID
    };

    //! RPC server endpoint dispatching inbound messages to registered handlers.
    //!
    //! @tparam Enum Message identifier enum type.
    template <typename Enum>
    class server
    {
    public:
        //! Constructs a server using protocol id/version from protocol_traits<Enum>.
        server(input_channel& upstream, output_channel& downstream)
        : upstream(upstream), downstream(downstream) {}

        //! Server error callback.
        //!
        //! Invoked for server-side protocol and dispatch errors.
        //! Default behavior throws std::runtime_error to preserve fail-fast
        //! semantics.
        void handle_error(const std::function<void(status, const std::string&)>& fun)
        {
            if (fun == nullptr)
            {
                throw std::invalid_argument("handle_error is null");
            }
            error_handler = fun;
        }

        //! Server exception transport callback.
        //!
        //! Invoked when a message handler throws.
        //! Callback must serialize exception data into downstream.
        //! Default behavior serializes built-in std::exception mappings.
        void handle_exception(const std::function<void(output_channel&, std::exception_ptr, int32_t)>& fun)
        {
            if (fun == nullptr)
            {
                throw std::invalid_argument("handle_exception is null");
            }
            exception_handler = fun;
        }

        //! Registers a handler for a specific message id.
        //!
        //! The callable must match the signature declared in message_traits<Func>.
        //! @tparam Func Message id.
        //! @tparam F Callable type.
        //! @param fn Handler callable.
        template <Enum Func, typename F>
        void handle(F&& fn)
        {
            using traits   = message_traits<Func>;
            using result_t = typename traits::result;
            using args_t   = typename traits::args;
            constexpr auto max_bytes = protocol_traits<Enum>::max_bytes;

            handlers[Func] = [this, fn = std::forward<F>(fn)] ( ) mutable {
                auto arguments = args_t{};
                try
                {
                    arguments = unpack<args_t>(upstream, max_bytes);
                }
                catch (const std::exception& ex)
                {
                    raise_error(status::EXCEPTION, ex.what());
                    return;
                }
                catch (...)
                {
                    raise_error(status::EXCEPTION, "srpc unknown server exception");
                    return;
                }

                if constexpr (std::is_void_v<result_t>)
                {
                    try
                    {
                        std::apply(fn, std::move(arguments));
                    }
                    catch (const std::exception&)
                    {
                        send_exception_response(std::current_exception(), max_bytes);
                        return;
                    }
                    catch (...)
                    {
                        send_exception_response(std::current_exception(), max_bytes);
                        return;
                    }
                    pack(downstream, status::SUCCESS, max_bytes);
                    downstream.flush();
                }
                else
                {
                    auto r = result_t{};
                    try
                    {
                        r = std::apply(fn, std::move(arguments));
                    }
                    catch (const std::exception&)
                    {
                        send_exception_response(std::current_exception(), max_bytes);
                        return;
                    }
                    catch (...)
                    {
                        send_exception_response(std::current_exception(), max_bytes);
                        return;
                    }
                    pack(downstream, status::SUCCESS, max_bytes);
                    pack(downstream, r, max_bytes);
                    downstream.flush();
                }
            };
        }

        //! Processes exactly one request and sends exactly one response.
        void once()
        {
            constexpr auto max_bytes = protocol_traits<Enum>::max_bytes;

            if (handshake == handshake_state::INVALID)
            {
                raise_error(status::INVALID_PROTOCOL, "srpc protocol mismatch");
                return;
            }

            if (handshake == handshake_state::PENDING)
            {
                try
                {
                    auto received_protocol_id      = unpack<uint16_t>(upstream, max_bytes);
                    auto received_protocol_version = unpack<uint16_t>(upstream, max_bytes);
                    if (received_protocol_id      != protocol_traits<Enum>::protocol_id
                     || received_protocol_version != protocol_traits<Enum>::protocol_version)
                    {
                        handshake = handshake_state::INVALID;
                        pack(downstream, status::INVALID_PROTOCOL, max_bytes);
                        downstream.flush();
                        raise_error(status::INVALID_PROTOCOL, "srpc protocol mismatch");
                        return;
                    }

                    handshake = handshake_state::DONE;
                }
                catch (...)
                {
                    handshake = handshake_state::INVALID;
                    throw;
                }
            }

            auto message = unpack<Enum>(upstream, max_bytes);
            auto it = handlers.find(message);
            if (it == handlers.end())
            {
                pack(downstream, status::NOT_IMPLEMENTED, max_bytes);
                downstream.flush();
                raise_error(status::NOT_IMPLEMENTED, "srpc message not implemented");
                return;
            }

            it->second();
        }

        //! Processes requests until upstream is closed.
        void run()
        {
            while (upstream.good())
            {
                once();
            }
        }

    private:
        void send_exception_response(std::exception_ptr exception, int32_t max_bytes)
        {
            pack(downstream, status::EXCEPTION, max_bytes);
            exception_handler(downstream, exception, max_bytes);
            downstream.flush();
        }

        void raise_error(status code, const std::string& message)
        {
            assert(error_handler);
            error_handler(code, message);
        }

        input_channel&  upstream;
        output_channel& downstream;
        handshake_state handshake = handshake_state::PENDING;

        std::function<void(status, const std::string&)>                   error_handler     = default_error_handler;
        std::function<void(output_channel&, std::exception_ptr, int32_t)> exception_handler = pack_default_exception;
        std::unordered_map<Enum, std::function<void()>>                   handlers;
    };

    //! RPC client endpoint for issuing typed remote calls.
    //!
    //! @tparam Enum Message identifier enum type.
    template <typename Enum>
    class client
    {
    public:
        //! Constructs a client using protocol id/version from protocol_traits<Enum>.
        client(output_channel& upstream, input_channel& downstream)
        : upstream(upstream), downstream(downstream) {}

        //! Client exception transport callback.
        //!
        //! Invoked when the server reports status::EXCEPTION.
        //! Callback must unpack exception data and throw an exception.
        //! Default behavior restores built-in std::exception mappings.
        void handle_exception(const std::function<void(input_channel&, int32_t)>& fun)
        {
            if (fun == nullptr)
            {
                throw std::invalid_argument("handle_exception is null");
            }
            exception_handler = fun;
        }

        //! Performs one remote call.
        //!
        //! @tparam Func Message id.
        //! @tparam Args Argument types.
        //! @param args Call arguments.
        //! @return remote call result value.
        //! @throws std::runtime_error If the server reports an error.
        template <Enum Func, typename... Args>
        auto call(Args&&... args) -> typename message_traits<Func>::result
        {
            using traits   = message_traits<Func>;
            using result_t = typename traits::result;
            using args_t   = typename traits::args;
            constexpr auto max_bytes = protocol_traits<Enum>::max_bytes;

            if (handshake == handshake_state::INVALID)
            {
                throw std::runtime_error("srpc protocol mismatch");
            }

            if (handshake == handshake_state::PENDING)
            {
                try
                {
                    pack(upstream, protocol_traits<Enum>::protocol_id, max_bytes);
                    pack(upstream, protocol_traits<Enum>::protocol_version, max_bytes);
                    handshake = handshake_state::DONE;
                }
                catch (...)
                {
                    handshake = handshake_state::INVALID;
                    throw;
                }
            }
            auto rpc_args = args_t{ std::forward<Args>(args)... };

            pack(upstream, Func, max_bytes);
            pack(upstream, rpc_args, max_bytes);
            upstream.flush();

            auto s = unpack<status>(downstream, max_bytes);
            switch (s)
            {
                using enum status;
                case SUCCESS:
                    if constexpr (std::is_void_v<result_t>)
                    {
                        return;
                    }
                    else
                    {
                        return unpack<result_t>(downstream, max_bytes);
                    }
                case EXCEPTION:
                    exception_handler(downstream, max_bytes);
                    throw std::logic_error("srpc exception translator did not throw");
                case NOT_IMPLEMENTED:
                    throw std::runtime_error("srpc message not implemented");                    
                case INVALID_PROTOCOL:
                default:
                    handshake = handshake_state::INVALID;
                    throw std::runtime_error("srpc protocol mismatch");
            }
        }

    private:
        output_channel& upstream;
        input_channel&  downstream;
        handshake_state handshake = handshake_state::PENDING;
        std::function<void(input_channel&, int32_t)> exception_handler = unpack_default_exception_and_throw;
    };
}
