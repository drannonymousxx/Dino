# RelayX ProGuard / R8 configuration

# Preserve all native methods and their declaring classes for JNI
-keepclasseswithmembernames class * {
    native <methods>;
}

# Preserve RelayX Core JNI classes
-keep class org.relayx.core.** { *; }

# Preserve data models
-keep class org.relayx.model.** { *; }

# Preserve AndroidX Security Crypto classes
-keep class androidx.security.crypto.** { *; }
