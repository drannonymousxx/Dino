cmake_minimum_required(VERSION 3.20)
project(relayx_android_jni VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(RELAYX_ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../../..")

include(FetchContent)
set(SODIUM_DISABLE_TESTS ON CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
FetchContent_Declare(libsodium
    GIT_REPOSITORY https://github.com/robinlinden/libsodium-cmake.git
    GIT_TAG 9b2848dfc1b917a9410f0de9d81059b26cbfaa8d
)
FetchContent_MakeAvailable(libsodium)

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

# Include paths
include_directories(
    ${RELAYX_ROOT_DIR}/include
    ${RELAYX_ROOT_DIR}/src
    ${RELAYX_ROOT_DIR}/gateway
    ${RELAYX_ROOT_DIR}/third_party/sqlite
    ${httplib_SOURCE_DIR}
)

# Core & Platform sources
add_library(relayx_jni SHARED
    ${RELAYX_ROOT_DIR}/src/android/relayx_jni.cpp
    ${RELAYX_ROOT_DIR}/src/android/AndroidNodeBridge.cpp
    ${RELAYX_ROOT_DIR}/src/common/Types.cpp
    ${RELAYX_ROOT_DIR}/src/common/Result.cpp
    ${RELAYX_ROOT_DIR}/src/common/MessageId.cpp
    ${RELAYX_ROOT_DIR}/src/common/DeviceId.cpp
    ${RELAYX_ROOT_DIR}/src/packet/Message.cpp
    ${RELAYX_ROOT_DIR}/src/packet/Packet.cpp
    ${RELAYX_ROOT_DIR}/src/protocol/PacketValidator.cpp
    ${RELAYX_ROOT_DIR}/src/protocol/BinarySerializer.cpp
    ${RELAYX_ROOT_DIR}/src/crypto/PublicKey.cpp
    ${RELAYX_ROOT_DIR}/src/crypto/PrivateKey.cpp
    ${RELAYX_ROOT_DIR}/src/crypto/DeviceIdentity.cpp
    ${RELAYX_ROOT_DIR}/src/crypto/MemoryKeyStore.cpp
    ${RELAYX_ROOT_DIR}/src/crypto/CryptoEngine.cpp
    ${RELAYX_ROOT_DIR}/src/crypto/ReplayFilter.cpp
    ${RELAYX_ROOT_DIR}/src/crypto/TrustPolicy.cpp
    ${RELAYX_ROOT_DIR}/src/storage/SqliteDb.cpp
    ${RELAYX_ROOT_DIR}/src/storage/SqliteStore.cpp
    ${RELAYX_ROOT_DIR}/src/transport/BleTransport.cpp
    ${RELAYX_ROOT_DIR}/gateway/GatewaySync.cpp
    ${RELAYX_ROOT_DIR}/gateway/GatewayClient.cpp
    ${RELAYX_ROOT_DIR}/third_party/sqlite/sqlite3.c
)

target_compile_definitions(relayx_jni PRIVATE HAVE_LIBSODIUM=1)

target_compile_definitions(relayx_jni PRIVATE
    SQLITE_THREADSAFE=1
    SQLITE_DEFAULT_WAL_SYNCHRONOUS=1
    SQLITE_OMIT_LOAD_EXTENSION=1
)

find_library(log-lib log)
# JNI headers (<jni.h>) are provided natively by NDK sysroot

target_link_libraries(relayx_jni
    ${log-lib}
    httplib::httplib
    sodium
)
