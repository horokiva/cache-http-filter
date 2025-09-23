// cache_entry.h
#pragma once
#include <string>
#include <chrono>
#include <memory>
#include <vector>
#include <mutex>
#include <condition_variable>
#include <unordered_map>
#include "envoy/http/header_map.h"
#include "envoy/buffer/buffer.h"
#include "envoy/http/filter.h"
#include "source/common/http/header_map_impl.h"
#include "source/common/buffer/buffer_impl.h"

namespace Envoy {
namespace Extensions {
namespace HttpFilters {
namespace CacheCoalesce {

struct CacheEntry {
  std::string key; // e.g., "example.com|/page?x=1"
  
  // Use concrete implementation for header storage
  std::unique_ptr<Envoy::Http::ResponseHeaderMapImpl> headers;
  Envoy::Buffer::OwnedImpl body;

  // Freshness tracking
  std::chrono::steady_clock::time_point created;
  std::chrono::seconds ttl{0};

  bool fresh() const {
    return std::chrono::steady_clock::now() - created < ttl;
  }
  
  // Helper to set headers from another header map
  void setHeaders(const Envoy::Http::ResponseHeaderMap& source_headers) {
    headers = Envoy::Http::ResponseHeaderMapImpl::create();
    Envoy::Http::ResponseHeaderMapImpl::copyFrom(*headers, source_headers);
  }
  
  // Helper to append body data
  void appendBody(const Envoy::Buffer::Instance& data) {
    body.add(data);
  }
};

// Forward declaration
class InFlightRequest;

} // namespace CacheCoalesce
} // namespace HttpFilters
} // namespace Extensions
} // namespace Envoy
