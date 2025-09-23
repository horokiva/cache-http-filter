// in_flight_request.h
#pragma once
#include "cache_entry.h"

namespace Envoy {
namespace Extensions {
namespace HttpFilters {
namespace CacheCoalesce {

// Tracks an in-flight request for coalescing
class InFlightRequest {
public:
  std::string key;
  std::vector<Envoy::Http::StreamDecoderFilterCallbacks*> waiting_callbacks;
  std::unique_ptr<CacheEntry> building_entry;
  mutable std::mutex mu_;
  std::condition_variable cv_;
  bool complete_{false};
  bool headers_received_{false};
  
  // Stream response headers to all waiting clients
  void streamHeaders(const Envoy::Http::ResponseHeaderMap& headers) {
    std::lock_guard<std::mutex> lock(mu_);
    if (headers_received_) return;
    
    headers_received_ = true;
    building_entry = std::make_unique<CacheEntry>();
    building_entry->key = key;
    building_entry->setHeaders(headers);
    
    // Stream headers to all waiting clients
    for (auto* callback : waiting_callbacks) {
      if (callback) {
        auto header_copy = Envoy::Http::ResponseHeaderMapImpl::create();
        Envoy::Http::ResponseHeaderMapImpl::copyFrom(*header_copy, headers);
        callback->encodeHeaders(std::move(header_copy), false, "cache-coalescing");
      }
    }
  }
  
  // Stream response data to all waiting clients
  void streamData(const Envoy::Buffer::Instance& data, bool end_stream) {
    std::lock_guard<std::mutex> lock(mu_);
    if (!building_entry) return;
    
    building_entry->appendBody(data);
    
    // Stream data to all waiting clients
    for (auto* callback : waiting_callbacks) {
      if (callback) {
        auto data_copy = std::make_unique<Envoy::Buffer::OwnedImpl>();
        data_copy->add(data);
        callback->encodeData(*data_copy, end_stream);
      }
    }
    
    if (end_stream) {
      complete_ = true;
      cv_.notify_all();
    }
  }
  
  // Add a waiting client to receive streamed data
  void addWaiter(Envoy::Http::StreamDecoderFilterCallbacks* callback) {
    std::lock_guard<std::mutex> lock(mu_);
    if (complete_) return; // Too late
    
    waiting_callbacks.push_back(callback);
    
    // If headers already arrived, send them immediately
    if (headers_received_ && building_entry && building_entry->headers) {
      auto header_copy = Envoy::Http::ResponseHeaderMapImpl::create();
      Envoy::Http::ResponseHeaderMapImpl::copyFrom(*header_copy, *building_entry->headers);
      callback->encodeHeaders(std::move(header_copy), false, "cache-coalescing");
      
      // If we also have body data, send it
      if (building_entry->body.length() > 0) {
        auto data_copy = std::make_unique<Envoy::Buffer::OwnedImpl>();
        data_copy->add(building_entry->body);
        callback->encodeData(*data_copy, complete_);
      }
    }
  }
  
  // Check if this request is complete
  bool isComplete() const {
    std::lock_guard<std::mutex> lock(mu_);
    return complete_;
  }
  
  // Get a copy of the completed entry for caching
  std::unique_ptr<CacheEntry> getCompletedEntry() {
    std::lock_guard<std::mutex> lock(mu_);
    if (!complete_ || !building_entry) return nullptr;
    
    auto entry = std::make_unique<CacheEntry>();
    entry->key = building_entry->key;
    if (building_entry->headers) {
      entry->setHeaders(*building_entry->headers);
    }
    entry->body.add(building_entry->body);
    return entry;
  }
};

} // namespace CacheCoalesce
} // namespace HttpFilters
} // namespace Extensions
} // namespace Envoy
