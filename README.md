# RelayX (Dino) – Offline‑first Emergency Messaging

**RelayX** (formerly Dino) is a cross‑platform emergency communication system that forwards critical messages across a mesh network without requiring Internet connectivity.

---

## 📂 Repository Layout
```
RelayX/
├─ .gitignore                # Ignored build artefacts, secrets and private docs
├─ README.md                 # **Public** – this file
├─ AGENTS.md                 # Internal engineering guide (not public)
├─ docs/                     # Internal documentation (excluded from public repo)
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
- **libsodium** (via CMake `FetchContent` – required for release builds)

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

> **Note:** Release builds intentionally fail without `libsodium` to avoid stub cryptography. Provide the pre‑built `.a` archives or build libsodium yourself before attempting `assembleRelease`.

---

## 📜 License
The project is licensed under the **MIT License**. See `LICENSE` for details.

---

*This README is intended for public consumption. Internal engineering notes remain in `docs/` and `AGENTS.md` which are excluded via `.gitignore`.*
