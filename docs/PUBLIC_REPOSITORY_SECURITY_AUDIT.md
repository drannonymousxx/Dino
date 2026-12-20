# Dino public repository security audit

Audit date: 20 December 2026.

## Scope and disposition

Dino (RelayX) is an experimental C++/Android peer-to-peer messaging project. The review covered the original 21 commits, the active source tree, all historical Git blobs, Android resources and build configuration, the native gateway and crypto code, and GitHub issues, pull requests, releases, tags and Actions artifacts. There was one branch and no tags, issues, pull requests, releases or Actions artifacts.

The original repository was retained privately because GitHub still returned its former commit by SHA after a history rewrite. The replacement repository was created independently, and only the sanitized branch was pushed to it. Direct lookups of four original commits and two diagnostic blobs in the replacement returned HTTP 404.

## Findings and remediation

| Severity | Finding | Resolution |
| --- | --- | --- |
| High | Prior commits included physical-device crash diagnostics, UI dumps, reference screenshots and internal documentation. | Removed those paths across reachable history. Restored reviewed public architecture documentation. |
| High | A fixed development encryption key was embedded in native source. | Removed all historical variants and replaced it in current code with installation-specific payload keys. Standalone demonstrations and tests use runtime-generated keys. Old ciphertext must be treated as potentially readable. |
| High | Earlier Android debug builds used stub cryptography and key storage could fall back to unencrypted preferences. | Debug and release builds use pinned libsodium. Encrypted storage failures stop identity setup, and legacy stub keys are rejected. |
| Medium | Prior Git author and committer metadata included a personal email. | Rewrote author and committer identities to GitHub noreply addresses. |
| Medium | Local alert history was persisted in ordinary preferences, and radio logs included peer identifiers. | Migrate alert text to encrypted preferences and remove peer addresses from explicit log messages. |
| High | Vendored SQLite and cpp-httplib were outdated, and libsodium build inputs were mutable. | Updated SQLite to 3.55.0 using its official archive and SHA3-256 checksum. Updated cpp-httplib to 0.72.0, pinned source commit revisions and verified the Gradle 8.9 wrapper JAR and distribution checksum against official values. |
| Medium | Gateway accepted legacy unauthenticated packets and allowed arbitrary browser origins to read packet metadata. | Require signed V2 packets and identity binding. Bound HTTP payload size, disable wildcard CORS and browser caching, and reject URLs that imply unsupported HTTPS. |
| Low | Repository lacked the MIT license file mentioned by the README and the redistributed font license. | Added MIT license and the Fredoka SIL Open Font License. |

## Verification

- A redacted scan of the original object's content examined 335 distinct blobs and 21 commits. Recognizable provider API keys, JWTs, remote credential URLs and private-key headers were not found. The historical fixed application key was independently identified during source review.
- A post-rewrite scan of the reachable histories found zero matches for the inspected provider-secret, private-key, personal-email, local-path, and former development-key patterns. Historical private paths were removed.
- All retained mascot PNGs were visually inspected. They contain mascot artwork with no apparent personal information or embedded EXIF metadata. The font license and Gradle Wrapper provenance were checked.
- A clean native Release build completed using MSVC and real libsodium. The original 165-case CTest suite passed. The final 166-case regression run also passed, including rejection of insecure legacy identity material.
- Final Android JVM checks passed 27/27. Gradle assembled an ARM64 debug APK using real libsodium, and the packaged native library was verified. A signed release APK, other final Android ABIs and physical-device communication were outside this validation.
- External advisory sources: [cpp-httplib releases](https://github.com/yhirose/cpp-httplib/releases/tag/v0.72.0), [SQLite releases](https://sqlite.org/chronology.html), [Gradle checksums](https://gradle.org/release-checksums/).

## Remaining deployment limitations

The source is prepared for public inspection. Dino remains a prototype for controlled testing, and must not be used as the sole means of emergency communication. Remote message decryption, recipient key exchange, enrolled peer authorization, encrypted/authenticated gateway transport, and real emergency-service delivery are not implemented. Gateway metadata must remain on a private network. Historical ciphertext produced by the old stub or development key requires separate handling by its owner.

The audit did not read live devices, hosted databases, external secret stores, or real user communications. The native advisories and selected dependency versions were reviewed; this is not a certification of all transitive Android dependencies or device security.

Do not push pre-rewrite clones to the replacement repository. Re-clone it and keep device logs, UI captures, signing material, and real alerts out of Git.
