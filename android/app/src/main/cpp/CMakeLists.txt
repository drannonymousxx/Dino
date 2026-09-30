cmake_minimum_required(VERSION 3.20)
project(relayx_android_jni VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(RELAYX_ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../../..")

# Include paths
include_directories(
    ${RELAYX_ROOT_DIR}/include
    ${RELAYX_ROOT_DIR}/src
    ${RELAYX_ROOT_DIR}/gateway
    ${RELAYX_ROOT_DIR}/third_party/sqlite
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

find_library(log-lib log)
find_package(JNI REQUIRED)

target_link_libraries(relayx_jni
    ${log-lib}
)
