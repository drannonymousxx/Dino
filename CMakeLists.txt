cmake_minimum_required(VERSION 3.20)
project(RelayX VERSION 0.1.0 LANGUAGES C CXX)


set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Bundled SQLite 3 amalgamation
add_library(sqlite3 STATIC
    third_party/sqlite/sqlite3.c
)
target_include_directories(sqlite3 PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sqlite
)
target_compile_definitions(sqlite3 PRIVATE
    SQLITE_THREADSAFE=1
    SQLITE_DEFAULT_WAL_SYNCHRONOUS=1
    SQLITE_OMIT_LOAD_EXTENSION=1
)
if(MSVC)
    target_compile_options(sqlite3 PRIVATE /W3)
endif()

option(RELAYX_ALLOW_STUB_CRYPTO "Allow building without libsodium (insecure, test-only)" OFF)

# Reusable core library target
add_library(relayx_core STATIC
    src/common/Types.cpp
    src/common/Result.cpp
    src/common/MessageId.cpp
    src/common/DeviceId.cpp
    src/packet/Message.cpp
    src/packet/Packet.cpp
    src/protocol/PacketValidator.cpp
    src/protocol/BinarySerializer.cpp
    src/crypto/PublicKey.cpp
    src/crypto/PrivateKey.cpp
    src/crypto/DeviceIdentity.cpp
    src/crypto/MemoryKeyStore.cpp
    src/crypto/CryptoEngine.cpp
    src/crypto/ReplayFilter.cpp
    src/crypto/TrustPolicy.cpp
    src/storage/SqliteDb.cpp
    src/storage/SqliteStore.cpp
)

target_include_directories(relayx_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(MSVC)
    target_compile_options(relayx_core PRIVATE /W4 /WX /utf-8)
else()
    target_compile_options(relayx_core PRIVATE -Wall -Wextra -Werror -Wpedantic)
endif()

# Disable third-party tests in FetchContent dependencies
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(SODIUM_DISABLE_TESTS ON CACHE BOOL "" FORCE)

include(FetchContent)

# libsodium dependency for Ed25519 and XChaCha20-Poly1305 AEAD cryptography
FetchContent_Declare(
    libsodium
    GIT_REPOSITORY https://github.com/robinlinden/libsodium-cmake.git
    GIT_TAG 9b2848dfc1b917a9410f0de9d81059b26cbfaa8d
)

FetchContent_MakeAvailable(libsodium)

# cpp-httplib — header-only HTTP/1.1 client+server (Phase 6 gateway+backend)
set(HTTPLIB_USE_OPENSSL_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_REQUIRE_OPENSSL OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_ZLIB_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_BROTLI_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_ZSTD_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    httplib
    GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
    GIT_TAG 573302761d94ac186b892938e112fec4e337f6da # v0.72.0
)
FetchContent_MakeAvailable(httplib)

if(TARGET sodium)
    target_link_libraries(relayx_core PUBLIC sodium sqlite3)
    target_compile_definitions(relayx_core PUBLIC HAVE_LIBSODIUM=1)
elseif(TARGET libsodium)
    target_link_libraries(relayx_core PUBLIC libsodium sqlite3)
    target_compile_definitions(relayx_core PUBLIC HAVE_LIBSODIUM=1)
else()
    if(NOT RELAYX_ALLOW_STUB_CRYPTO)
        message(FATAL_ERROR "libsodium not found. Set RELAYX_ALLOW_STUB_CRYPTO=ON only for testing.")
    endif()
    target_link_libraries(relayx_core PUBLIC sqlite3)
endif()

# Minimal Phase 1-3 node smoke-test executable
add_executable(relayx_node
    src/main.cpp
)
target_link_libraries(relayx_node PRIVATE relayx_core)
if(MSVC)
    target_compile_options(relayx_node PRIVATE /W4 /WX /utf-8)
else()
    target_compile_options(relayx_node PRIVATE -Wall -Wextra -Werror -Wpedantic)
endif()

# ── Phase 4: PC Mesh Simulator ────────────────────────────────────────────────

# Static library containing shared simulator implementation (used by both
# relayx_sim executable and the Phase 4 unit test suite).
add_library(relayx_sim_lib STATIC
    simulator/SimTransport.cpp
    simulator/SimTopology.cpp
    simulator/SimNode.cpp
    simulator/Router.cpp
)

target_include_directories(relayx_sim_lib
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/simulator
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/simulator/include
)

target_link_libraries(relayx_sim_lib PUBLIC relayx_core)

if(MSVC)
    target_compile_options(relayx_sim_lib PRIVATE /W4 /WX /utf-8)
else()
    target_compile_options(relayx_sim_lib PRIVATE -Wall -Wextra -Werror -Wpedantic)
endif()

# Simulator executable — deterministic multi-node demonstration.
add_executable(relayx_sim
    simulator/main.cpp
)
target_link_libraries(relayx_sim PRIVATE relayx_sim_lib relayx_gateway_lib)
if(MSVC)
    target_compile_options(relayx_sim PRIVATE /W4 /WX /utf-8)
else()
    target_compile_options(relayx_sim PRIVATE -Wall -Wextra -Werror -Wpedantic)
endif()

# ── Phase 6: Gateway + Backend ───────────────────────────────────────────────

# Gateway library: IGatewayBackend interface + GatewaySync orchestrator
add_library(relayx_gateway_lib STATIC
    gateway/GatewaySync.cpp
)
target_include_directories(relayx_gateway_lib
    PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/gateway
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/gateway
)
target_link_libraries(relayx_gateway_lib PUBLIC relayx_core)
if(MSVC)
    target_compile_options(relayx_gateway_lib PRIVATE /W4 /WX /utf-8)
else()
    target_compile_options(relayx_gateway_lib PRIVATE -Wall -Wextra -Werror -Wpedantic)
endif()

# Backend server library: PacketServer + HTTP gateway client
add_library(relayx_backend_lib STATIC
    backend/PacketServer.cpp
    gateway/GatewayClient.cpp
)
target_include_directories(relayx_backend_lib
    PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/backend
            ${CMAKE_CURRENT_SOURCE_DIR}/gateway
            ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/backend
            ${CMAKE_CURRENT_SOURCE_DIR}/gateway
)
target_link_libraries(relayx_backend_lib PUBLIC relayx_core httplib::httplib)
# On Windows, httplib needs Winsock.
if(WIN32)
    target_link_libraries(relayx_backend_lib PUBLIC ws2_32)
endif()
if(MSVC)
    # httplib is a third-party header — suppress warnings from its includes.
    target_compile_options(relayx_backend_lib PRIVATE /W3 /utf-8)
else()
    target_compile_options(relayx_backend_lib PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Backend server executable
add_executable(relayx_backend
    backend/main.cpp
)
target_link_libraries(relayx_backend PRIVATE relayx_backend_lib relayx_gateway_lib)
if(MSVC)
    target_compile_options(relayx_backend PRIVATE /W4 /WX /utf-8)
else()
    target_compile_options(relayx_backend PRIVATE -Wall -Wextra -Werror -Wpedantic)
endif()

# ── Phase 8: Android + C++ NDK/JNI Integration ──────────────────────────────

add_library(relayx_android_lib STATIC
    src/android/AndroidNodeBridge.cpp
    src/transport/BleTransport.cpp
)
target_include_directories(relayx_android_lib
    PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/src/android
            ${CMAKE_CURRENT_SOURCE_DIR}/include
            ${CMAKE_CURRENT_SOURCE_DIR}/gateway
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/android
)
target_link_libraries(relayx_android_lib PUBLIC relayx_core relayx_gateway_lib relayx_backend_lib)
if(MSVC)
    target_compile_options(relayx_android_lib PRIVATE /W4 /WX /utf-8)
else()
    target_compile_options(relayx_android_lib PRIVATE -Wall -Wextra -Werror -Wpedantic)
endif()

# JNI Shared Library target (when JNI headers are available)
find_package(JNI QUIET)
if(JNI_FOUND)
    add_library(relayx_jni SHARED
        src/android/relayx_jni.cpp
    )
    target_include_directories(relayx_jni PRIVATE ${JNI_INCLUDE_DIRS} ${CMAKE_CURRENT_SOURCE_DIR}/src/android)
    target_link_libraries(relayx_jni PRIVATE relayx_android_lib)
    if(MSVC)
        target_compile_options(relayx_jni PRIVATE /W3 /utf-8)
    endif()
endif()

# ─────────────────────────────────────────────────────────────────────────────

# Automated Unit Test Suite
include(CTest)
enable_testing()

FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG f8d7d77c06936315286eb55f8de22cd23c188571 # v1.14.0
)

# Prevent overriding the parent project's compiler/linker settings on Windows
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

add_executable(relayx_tests
    tests/unit/test_message.cpp
    tests/unit/test_packet.cpp
    tests/unit/test_serializer.cpp
    tests/unit/test_crypto.cpp
    tests/unit/test_security_negative.cpp
    tests/unit/test_storage.cpp
    tests/unit/test_sim_transport.cpp
    tests/unit/test_sim_node_topology.cpp
    tests/unit/test_routing.cpp
    tests/unit/test_gateway.cpp
    tests/unit/test_android_bridge.cpp
    tests/unit/test_ble_transport.cpp
)
target_link_libraries(relayx_tests PRIVATE relayx_core relayx_sim_lib relayx_gateway_lib relayx_android_lib gtest_main)
target_include_directories(relayx_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/android
    ${CMAKE_CURRENT_SOURCE_DIR}/simulator
    ${CMAKE_CURRENT_SOURCE_DIR}/simulator/include
    ${CMAKE_CURRENT_SOURCE_DIR}/gateway
)
if(MSVC)
    target_compile_options(relayx_tests PRIVATE /W4 /WX /utf-8)
else()
    target_compile_options(relayx_tests PRIVATE -Wall -Wextra -Werror -Wpedantic)
endif()

include(GoogleTest)
gtest_discover_tests(relayx_tests)


