# srpc - simple rempte procedure calls
# Copyright 2011-2023 Sean Farrell
#
# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documentation files(the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
# copies of the Software, and to permit persons to whom the Software is
# furnished to do so, subject to the following conditions :
#
# The above copyright notice and this permission notice shall be included in all
# copies or substantial portions of the Software.
#
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.IN NO EVENT SHALL THE
# AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
# SOFTWARE.


cmake_minimum_required(VERSION 4.2)

project(srpc
    VERSION 0.1.0
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CMakePackageConfigHelpers)
include(GNUInstallDirs)

add_library(srpc INTERFACE)
add_library(srpc::srpc ALIAS srpc)
target_include_directories(srpc INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_features(srpc INTERFACE cxx_std_23)

install(TARGETS srpc
    EXPORT srpcTargets
)
install(DIRECTORY include/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
install(EXPORT srpcTargets
    FILE srpcTargets.cmake
    NAMESPACE srpc::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/srpc
)

configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/srpcConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/srpcConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/srpc
)
write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/srpcConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/srpcConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/srpcConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/srpc
)

option(SRPC_BUILD_TESTING "Build srpc tests" ${PROJECT_IS_TOP_LEVEL})

if(SRPC_BUILD_TESTING)
    include(CTest)
    find_package(GTest CONFIG REQUIRED)

    add_executable(srpc-test
        test/srpc_test.cpp
        test/srpc_net_test.cpp
    )
    target_link_libraries(srpc-test PRIVATE srpc::srpc GTest::gtest GTest::gtest_main)

    include(GoogleTest)
    gtest_discover_tests(srpc-test)
endif()
