// ring_buffer.h
#pragma once
#include <vector>
#include <mutex>
#include <memory>
#include <unordered_map>
#include "cache_entry.h"
#include "in_flight_request.h"

namespace Envoy {
namespace Extensions {
namespace HttpFilters {
namespace CacheCoalesce {

class RingBuffer {
public:
  RingBuffer(size_t capacity, std::chrono::seconds ttl)
    : buf_(capacity), ttl_(ttl) {}

  // Find the newest fresh entry matching key (scan from newest → oldest)
  std::shared_ptr<CacheEntry> find(const std::string& key) {
    std::lock_guard<std::mutex> lock(mu_);
    if (buf_.empty()) return nullptr;
    
    for (size_t i = 0; i < buf_.size(); ++i) {
      size_t idx = (write_pos_ + buf_.size() - 1 - i) % buf_.size();
      if (!buf_[idx]) continue;
      if (!buf_[idx]->fresh()) continue;
      if (buf_[idx]->key == key) {
        // Return a copy for thread safety
        auto copy = std::make_shared<CacheEntry>();
        copy->key = buf_[idx]->key;
        if (buf_[idx]->headers) {
          copy->setHeaders(*buf_[idx]->headers);
        }
        copy->body.add(buf_[idx]->body);
        copy->created = buf_[idx]->created;
        copy->ttl = buf_[idx]->ttl;
        return copy;
      }
    }
    return nullptr;
  }

  // Check if request is already in-flight, or create new in-flight tracker
  std::shared_ptr<InFlightRequest> findOrCreateInFlight(const std::string& key) {
    std::lock_guard<std::mutex> lock(mu_);
    
    auto it = in_flight_.find(key);
    if (it != in_flight_.end()) {
      return it->second; // Request already in flight
    }
    
    // Create new in-flight request tracker
    auto in_flight = std::make_shared<InFlightRequest>();
    in_flight->key = key;
    in_flight_[key] = in_flight;
    return in_flight;
  }
  
  // Check if a request is currently in-flight
  std::shared_ptr<InFlightRequest> findInFlight(const std::string& key) {
    std::lock_guard<std::mutex> lock(mu_);
    auto it = in_flight_.find(key);
    return (it != in_flight_.end()) ? it->second : nullptr;
  }
  
  // Complete an in-flight request and cache the result
  void completeInFlight(const std::string& key, std::unique_ptr<CacheEntry> entry) {
    std::lock_guard<std::mutex> lock(mu_);
    
    // Remove from in-flight tracking
    in_flight_.erase(key);
    
    // Insert into ring buffer cache
    insert(std::move(entry));
  }

  // Insert/overwrite at current write position
  void insert(std::unique_ptr<CacheEntry> entry) {
    // Note: mu_ should already be locked by caller or this should be private
    if (buf_.empty() || !entry) return;
    
    entry->created = std::chrono::steady_clock::now();
    entry->ttl = ttl_;
    buf_[write_pos_] = std::move(entry);
    write_pos_ = (write_pos_ + 1) % buf_.size();
  }

private:
  mutable std::mutex mu_;
  std::vector<std::unique_ptr<CacheEntry>> buf_;
  std::unordered_map<std::string, std::shared_ptr<InFlightRequest>> in_flight_;
  size_t write_pos_{0};
  std::chrono::seconds ttl_;
};

} // namespace CacheCoalesce
} // namespace HttpFilters  
} // namespace Extensions
} // namespace Envoy
