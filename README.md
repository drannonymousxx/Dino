# RelayX (Dino) – Offline‑first Emergency Messaging

**RelayX** (Dino) is an experimental offline-first emergency messaging prototype that relays signed packets over a Bluetooth mesh.

---

## 📂 Repository Layout
```
RelayX/
├─ .gitignore                # Ignored build artefacts, secrets and private docs
├─ README.md                 # **Public** – this file
├─ docs/                     # Public architecture and security audit
├─ include/                  # Public C++ headers (relayx/*)
├─ src/                      # Core C++ implementation
├─ backend/                  # Server‑side packet handling
├─ android/                  # Android app (Kotlin UI + NDK bridge)
├─ tests/                    # GoogleTest unit tests
├─ build/                    # Ninja build output (ignored)
└─ CMakeLists.txt            # Top‑level CMake configuration
```

## 🛠️ Build Prerequisites
- **C++20 compiler** (MSVC 19.30+, GCC 10+, Clang 12+)
- **CMake 3.20+** with **Ninja** generator
- **Android SDK/NDK** for the Android module (Gradle 8.x)
- **libsodium** (pinned source built via CMake FetchContent, required for Android and native builds)

## 📦 Build & Test Commands (Windows PowerShell)
```powershell
# Configure the project (Ninja generator)
cmake -S . -B build -G Ninja

# Build all targets (core library, Android bridge, tests)
cmake --build build

# Run the native test suite
ctest --test-dir build --output-on-failure

# Android unit tests (debug)
./android/gradlew.bat -p android testDebugUnitTest
```

Android debug and release builds compile the pinned libsodium source. Native builds require libsodium by default.

## Security and usage limitations

- This is a development prototype. Use synthetic alert content and a controlled test network. It has no verified emergency-service delivery, recipient key exchange, or cross-device payload decryption.
- New Android messages are encrypted using an installation-specific key derived from the device identity. Historic messages created with the former development key must be treated as potentially readable.
- Device private keys and saved alert text are stored in Android Keystore-backed encrypted preferences. Key storage errors prevent identity initialization.
- The gateway is an HTTP prototype intended for a loopback or trusted isolated network. Packet signatures verify origin identity binding, while participation is open to independently generated identities. Keep gateway access behind a private network.
- Device logs, UI dumps, backups, signing keys, and developer settings must remain outside Git.

See [Architecture](docs/ARCHITECTURE.md) and the [public repository security audit](docs/PUBLIC_REPOSITORY_SECURITY_AUDIT.md).

---

## 📜 License
Project source code is licensed under the **MIT License**. See `LICENSE` for details. The bundled Fredoka font is covered by the [SIL Open Font License](third_party/Fredoka-OFL.txt). SQLite is in the public domain.

---
