// cache_store.h
#pragma once
#include <unordered_map>
#include <mutex>
#include <memory>
#include <string>
#include "ring_buffer.h"

namespace Envoy {
namespace Extensions {
namespace HttpFilters {
namespace CacheCoalesce {

class CacheStore {
public:
  CacheStore(size_t per_ring_capacity, std::chrono::seconds ttl)
    : capacity_(per_ring_capacity), ttl_(ttl) {}

  // Lookup cached entry by host + key
  std::shared_ptr<CacheEntry> lookup(const std::string& host, const std::string& key) {
    auto* ring = getRing(host);
    return ring ? ring->find(key) : nullptr;
  }

  // Insert entry into the appropriate host's ring buffer
  void insert(const std::string& host, std::unique_ptr<CacheEntry> entry) {
    auto* ring = getOrCreateRing(host);
    if (ring) {
      std::lock_guard<std::mutex> ring_lock(ring_creation_mu_); // Protect ring operations
      ring->insert(std::move(entry));
    }
  }
  
  // Get ring buffer for a host (read-only access)
  RingBuffer* getRing(const std::string& host) {
    std::shared_lock<std::shared_mutex> lock(rings_mu_);
    auto it = rings_.find(host);
    return (it != rings_.end()) ? it->second.get() : nullptr;
  }
  
  // Get or create ring buffer for a host
  RingBuffer* getOrCreateRing(const std::string& host) {
    {
      std::shared_lock<std::shared_mutex> read_lock(rings_mu_);
      auto it = rings_.find(host);
      if (it != rings_.end()) {
        return it->second.get();
      }
    }
    
    // Need to create new ring - acquire write lock
    std::unique_lock<std::shared_mutex> write_lock(rings_mu_);
    
    // Double-check pattern - another thread might have created it
    auto it = rings_.find(host);
    if (it != rings_.end()) {
      return it->second.get();
    }
    
    // Create new ring buffer for this host
    auto ring_buffer = std::make_unique<RingBuffer>(capacity_, ttl_);
    auto* ptr = ring_buffer.get();
    rings_.emplace(host, std::move(ring_buffer));
    return ptr;
  }
  
  // Get statistics about the cache
  struct CacheStats {
    size_t total_rings;
    size_t total_entries;
    size_t in_flight_requests;
  };
  
  CacheStats getStats() const {
    std::shared_lock<std::shared_mutex> lock(rings_mu_);
    CacheStats stats{};
    stats.total_rings = rings_.size();
    // Note: Would need to iterate through rings to count entries and in-flight requests
    // This is a simplified version
    return stats;
  }

private:
  mutable std::shared_mutex rings_mu_;
  mutable std::mutex ring_creation_mu_; // Separate mutex for ring operations
  std::unordered_map<std::string, std::unique_ptr<RingBuffer>> rings_;
  size_t capacity_;
  std::chrono::seconds ttl_;
};

} // namespace CacheCoalesce
} // namespace HttpFilters
} // namespace Extensions  
} // namespace Envoy
