// relayx_jni.cpp — Phase 8/9 JNI native implementation bridging Java/Kotlin to C++ core & BleTransport.

#include <jni.h>

#include "AndroidNodeBridge.hpp"

#include <memory>
#include <string>
#include <vector>

using namespace relayx::android;
using namespace relayx;

namespace {

class JniString {
public:
    JniString(JNIEnv* env, jstring str) : env_(env), str_(str) {
        if (str_) {
            chars_ = env_->GetStringUTFChars(str_, nullptr);
        }
    }

    ~JniString() {
        if (str_ && chars_) {
            env_->ReleaseStringUTFChars(str_, chars_);
        }
    }

    const char* c_str() const { return chars_ ? chars_ : ""; }
    std::string to_std_string() const { return chars_ ? std::string(chars_) : std::string(); }

private:
    JNIEnv* env_;
    jstring str_;
    const char* chars_ = nullptr;
};

AndroidNodeBridge* get_bridge_ptr(jlong handle) {
    if (handle == 0) return nullptr;
    return reinterpret_cast<AndroidNodeBridge*>(handle);
}

} // namespace

extern "C" {

JNIEXPORT jstring JNICALL
Java_org_relayx_core_RelayXCore_nativeGetVersion(JNIEnv* env, jclass /*clazz*/) {
    std::string ver = AndroidNodeBridge::version_string();
    return env->NewStringUTF(ver.c_str());
}

JNIEXPORT jstring JNICALL
Java_org_relayx_core_RelayXCore_nativeGenerateDeviceIdentity(JNIEnv* env, jclass /*clazz*/) {
    try {
        std::string json = AndroidNodeBridge::generate_identity_json();
        return env->NewStringUTF(json.c_str());
    } catch (...) {
        return env->NewStringUTF("{}");
    }
}

JNIEXPORT jlong JNICALL
Java_org_relayx_core_RelayXCore_nativeCreateNode(
    JNIEnv* env, jclass /*clazz*/,
    jstring jDbPath, jstring jPubKeyHex, jstring jPrivKeyHex, jboolean isGateway
) {
    try {
        std::string db_path = JniString(env, jDbPath).to_std_string();
        std::string pub_hex = JniString(env, jPubKeyHex).to_std_string();
        std::string priv_hex = JniString(env, jPrivKeyHex).to_std_string();

        auto res = AndroidNodeBridge::create(db_path, pub_hex, priv_hex, isGateway == JNI_TRUE);
        if (res.is_err()) {
            return 0;
        }

        AndroidNodeBridge* bridge = res.value().release();
        return reinterpret_cast<jlong>(bridge);
    } catch (...) {
        return 0;
    }
}

JNIEXPORT void JNICALL
Java_org_relayx_core_RelayXCore_nativeDestroyNode(JNIEnv* /*env*/, jclass /*clazz*/, jlong handle) {
    AndroidNodeBridge* bridge = get_bridge_ptr(handle);
    if (bridge) {
        delete bridge;
    }
}

JNIEXPORT jstring JNICALL
Java_org_relayx_core_RelayXCore_nativeCreateAndSignPacket(
    JNIEnv* env, jclass /*clazz*/,
    jlong handle, jint typeCode, jint priorityCode, jint ttl, jbyteArray jPayload
) {
    AndroidNodeBridge* bridge = get_bridge_ptr(handle);
    if (!bridge) {
        return env->NewStringUTF("");
    }

    try {
        std::vector<uint8_t> payload;
        if (jPayload != nullptr) {
            jsize len = env->GetArrayLength(jPayload);
            if (len > 0) {
                payload.resize(static_cast<std::size_t>(len));
                env->GetByteArrayRegion(jPayload, 0, len, reinterpret_cast<jbyte*>(payload.data()));
            }
        }

        PacketType type = static_cast<PacketType>(typeCode);
        Priority priority = static_cast<Priority>(priorityCode);

        auto res = bridge->create_and_sign_packet(type, priority, static_cast<uint32_t>(ttl), payload);
        if (res.is_err()) {
            return env->NewStringUTF("");
        }

        return env->NewStringUTF(res.value().c_str());
    } catch (...) {
        return env->NewStringUTF("");
    }
}

JNIEXPORT jint JNICALL
Java_org_relayx_core_RelayXCore_nativeGetStoredPacketCount(JNIEnv* /*env*/, jclass /*clazz*/, jlong handle) {
    AndroidNodeBridge* bridge = get_bridge_ptr(handle);
    if (!bridge) return 0;
    return static_cast<jint>(bridge->stored_packet_count());
}

JNIEXPORT jstring JNICALL
Java_org_relayx_core_RelayXCore_nativeGetPacketMetadataList(JNIEnv* env, jclass /*clazz*/, jlong handle) {
    AndroidNodeBridge* bridge = get_bridge_ptr(handle);
    if (!bridge) return env->NewStringUTF("{\"packets\":[],\"count\":0}");

    try {
        std::string json = bridge->get_packet_metadata_json();
        return env->NewStringUTF(json.c_str());
    } catch (...) {
        return env->NewStringUTF("{\"packets\":[],\"count\":0}");
    }
}

JNIEXPORT jint JNICALL
Java_org_relayx_core_RelayXCore_nativeSyncGatewayOnce(
    JNIEnv* env, jclass /*clazz*/,
    jlong handle, jstring jBackendUrl
) {
    AndroidNodeBridge* bridge = get_bridge_ptr(handle);
    if (!bridge) return -1;

    try {
        std::string backend_url = JniString(env, jBackendUrl).to_std_string();
        auto res = bridge->sync_gateway(backend_url);
        if (res.is_err()) return -1;
        return static_cast<jint>(res.value());
    } catch (...) {
        return -1;
    }
}

// ── Phase 9: Real Device Networking JNI Extensions ─────────────────────────

JNIEXPORT void JNICALL
Java_org_relayx_core_RelayXCore_nativeRegisterPeer(
    JNIEnv* env, jclass /*clazz*/,
    jlong handle, jstring jPeerId
) {
    AndroidNodeBridge* bridge = get_bridge_ptr(handle);
    if (!bridge) return;
    std::string peer_id = JniString(env, jPeerId).to_std_string();
    bridge->register_peer(peer_id, true);
}

JNIEXPORT void JNICALL
Java_org_relayx_core_RelayXCore_nativeUnregisterPeer(
    JNIEnv* env, jclass /*clazz*/,
    jlong handle, jstring jPeerId
) {
    AndroidNodeBridge* bridge = get_bridge_ptr(handle);
    if (!bridge) return;
    std::string peer_id = JniString(env, jPeerId).to_std_string();
    bridge->unregister_peer(peer_id);
}

JNIEXPORT jint JNICALL
Java_org_relayx_core_RelayXCore_nativeReceivePeerBytes(
    JNIEnv* env, jclass /*clazz*/,
    jlong handle, jstring jPeerId, jbyteArray jChunk
) {
    AndroidNodeBridge* bridge = get_bridge_ptr(handle);
    if (!bridge || jChunk == nullptr) return -1;

    std::string peer_id = JniString(env, jPeerId).to_std_string();
    jsize len = env->GetArrayLength(jChunk);
    if (len <= 0) return 0;
    if (len > 65536) return -1; // Upper bound check against memory exhaustion

    std::vector<uint8_t> chunk(len);
    env->GetByteArrayRegion(jChunk, 0, len, reinterpret_cast<jbyte*>(chunk.data()));

    auto res = bridge->receive_peer_bytes(peer_id, chunk);
    return res.is_ok() ? 0 : -1;
}

JNIEXPORT jbyteArray JNICALL
Java_org_relayx_core_RelayXCore_nativeGetPendingOutboundBytes(
    JNIEnv* env, jclass /*clazz*/,
    jlong handle, jstring jPeerId, jint maxBytes
) {
    AndroidNodeBridge* bridge = get_bridge_ptr(handle);
    if (!bridge || maxBytes <= 0) return env->NewByteArray(0);

    std::string peer_id = JniString(env, jPeerId).to_std_string();
    auto bytes = bridge->get_pending_outbound(peer_id, static_cast<std::size_t>(maxBytes));

    jbyteArray jResult = env->NewByteArray(static_cast<jsize>(bytes.size()));
    if (bytes.size() > 0) {
        env->SetByteArrayRegion(jResult, 0, static_cast<jsize>(bytes.size()), reinterpret_cast<const jbyte*>(bytes.data()));
    }
    return jResult;
}

} // extern "C"
