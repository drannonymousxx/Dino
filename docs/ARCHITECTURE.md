# ARCHITECTURE.md — RelayX Core Architecture

## Core Architectural Principle
`relayx_core` is a platform-independent C++20 core library. It enforces zero coupling to Android, JNI, Bluetooth, Wi-Fi Direct, HTTP, Crow, UI, database, or network transport layers.

```
       [ PC Simulator ]     [ Android App (NDK) ]     [ Gateway Node ]
              \                      |                     /
               \                     v                    /
                +--------> [ relayx_core (C++20) ] <-----+
```

## Layered Design

```
+-----------------------------------------------------------------+
|                     Protocol Layer                              |
|   Serializer (Binary Frame)   |   PacketValidator (Validation)  |
+-----------------------------------------------------------------+
|                      Domain Models                              |
|   Packet (Protocol Envelope)  |   Message (Emergency Content)   |
+-----------------------------------------------------------------+
|                      Common Abstractions                        |
|   ProtocolVersion | MessageId | DeviceId | Result<T,E> | Types |
+-----------------------------------------------------------------+
```

## Packet Envelope vs Message Domain Model
- **`Packet`**: Generic network envelope carrying protocol metadata (`protocol_version`, `packet_type`, `priority`, `ttl`, `hop_count`, `created_at`, `expires_at`, `origin_device_id`, binary `payload`). Any packet type (`MESSAGE`, `ACK`, `PEER_HELLO`, `PEER_CAPABILITY`, `SYNC_REQUEST`, `SYNC_RESPONSE`, `SYNC_ACK`) uses this envelope.
- **`Message`**: Business model for logical emergency communications. For `MESSAGE` packets, the serialized `Message` forms the payload of the `Packet`.

## Repository Layout & Build Targets

| Directory | CMake Target | Role |
|:---|:---|:---|
| `include/` + `src/common/` `src/packet/` `src/protocol/` `src/crypto/` `src/storage/` | `relayx_core` (static lib) | Platform-independent C++20 core: types, serialization, crypto (libsodium), SQLite storage. Zero coupling to Android, JNI, or network layers. |
| `src/main.cpp` | `relayx_node` (executable) | Minimal smoke-test node that exercises the Phase 1–3 stack. |
| `simulator/` | `relayx_sim_lib` (static lib) + `relayx_sim` (executable) | In-process deterministic mesh simulator — no hardware required. |
| `gateway/` | `relayx_gateway_lib` (static lib) | `IGatewayBackend` interface and `GatewaySync` orchestrator. |
| `backend/` + `gateway/GatewayClient.cpp` | `relayx_backend_lib` (static lib) + `relayx_backend` (executable) | HTTP/1.1 packet-server and gateway client (cpp-httplib). |
| `src/android/` + `src/transport/` | `relayx_android_lib` (static lib) + `relayx_jni` (shared lib, JNI) | Android NDK bridge (`AndroidNodeBridge`) and BLE transport framing. |
| `android/` | Gradle / Android Studio project | Kotlin UI layer (`MainActivity`, BLE scanning) that loads `librelayx_jni.so`. |
| `tests/unit/` | `relayx_tests` (executable, CTest) | GoogleTest suite — 161 unit tests covering core, simulator, gateway, and Android bridge. |