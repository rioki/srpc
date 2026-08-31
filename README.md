# Simple remote Procedure Call

srpc is a small C++23 header-only library for simple remote procedure calls.
It provides typed client/server RPC dispatch over abstract byte channels.

## Features

- Header-only C++23 library
- Compile-time message signatures
- Client/server request dispatch
- Stream-backed channels
- TCP channel and listener support on POSIX systems
- CMake package install support

## Requirements

- CMake 4.2 or newer
- A C++23 compiler
- Ninja when using the provided presets
- vcpkg for test dependencies

## Building

Configure and build with the provided CMake presets:

```sh
cmake --preset debug
cmake --build --preset debug
```

Run the test suite:

```sh
ctest --preset debug
```

The presets expect `VCPKG_ROOT` to point at a vcpkg checkout so CMake can find
the test dependency on GoogleTest.

## Usage

Include the core header for in-process or custom-channel RPC:

```cpp
#include <srpc.h>
```

Include the network header for TCP channels:

```cpp
#include <srpc_net.h>
```

Define an enum for message ids, specialize `srpc::protocol_traits` for the enum,
and specialize `srpc::message_traits` for each message id using
`srpc::signature<Result, Args...>`.

See `test/srpc_test.cpp` and `test/srpc_net_test.cpp` for complete examples.

## History

srpc is a reimagining of `rioki/spdr`. That lineage is why some source files
carry a first copyright year of 2011 even though this repository was created in
2026. srpc took its current shape in 2026.

## License

srpc is distributed under the MIT License. See `LICENSE.txt` for details.
