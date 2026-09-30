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
    GIT_TAG master
)

FetchContent_MakeAvailable(libsodium)

if(TARGET sodium)
    target_link_libraries(relayx_core PUBLIC sodium sqlite3)
    target_compile_definitions(relayx_core PUBLIC HAVE_LIBSODIUM=1)
elseif(TARGET libsodium)
    target_link_libraries(relayx_core PUBLIC libsodium sqlite3)
    target_compile_definitions(relayx_core PUBLIC HAVE_LIBSODIUM=1)
else()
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
target_link_libraries(relayx_sim PRIVATE relayx_sim_lib)
if(MSVC)
    target_compile_options(relayx_sim PRIVATE /W4 /WX /utf-8)
else()
    target_compile_options(relayx_sim PRIVATE -Wall -Wextra -Werror -Wpedantic)
endif()

# ─────────────────────────────────────────────────────────────────────────────

# Automated Unit Test Suite
include(CTest)
enable_testing()

FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.14.0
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
)
target_link_libraries(relayx_tests PRIVATE relayx_core relayx_sim_lib gtest_main)
target_include_directories(relayx_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/simulator
    ${CMAKE_CURRENT_SOURCE_DIR}/simulator/include
)
if(MSVC)
    target_compile_options(relayx_tests PRIVATE /W4 /WX /utf-8)
else()
    target_compile_options(relayx_tests PRIVATE -Wall -Wextra -Werror -Wpedantic)
endif()

include(GoogleTest)
gtest_discover_tests(relayx_tests)


