#ifndef RELAYX_STORAGE_IREPLAY_STORE_HPP
#define RELAYX_STORAGE_IREPLAY_STORE_HPP

// STORE-005,006,013,014: Replay-hash persistence interface.

#include "relayx/storage/IPacketStore.hpp"
#include "relayx/crypto/ReplayFilter.hpp"
#include "relayx/common/Result.hpp"

#include <cstdint>
#include <string>

namespace relayx {

// STORE-005..006,013..014: Abstract replay-filter persistence contract.
// Dual-write strategy: MemoryReplayFilter handles fast in-memory lookups;
// IReplayStore persists seen hashes so replay protection survives restarts.
class IReplayStore {
public:
    virtual ~IReplayStore() = default;

    // STORE-005,013: Persist a newly-seen replay hash.
    // Returns CapacityExceeded if MAX_REPLAY_ENTRIES is reached.
    virtual Result<void, StoreErrorCode>
        mark_seen(const std::string& replay_hash, uint64_t expires_at) = 0;

    // Returns true if the hash is stored and has not expired.
    virtual bool is_seen(const std::string& replay_hash,
                         uint64_t current_time) const = 0;

    // STORE-006,014: Populate filter from all non-expired stored hashes.
    // Call once on startup before processing any packets.
    virtual Result<void, StoreErrorCode>
        load_into(IReplayFilter& filter, uint64_t current_time) const = 0;

    // STORE-007: Delete all replay rows where expires_at < current_time.
    // Returns the number of deleted rows.
    virtual Result<int, StoreErrorCode>
        purge_expired_replay(uint64_t current_time) = 0;
};

} // namespace relayx

#endif // RELAYX_STORAGE_IREPLAY_STORE_HPP
