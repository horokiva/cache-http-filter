// cache_filter.cc
#include "cache_filter.h"
#include "envoy/http/codes.h"
#include "source/common/http/utility.h"
#include "source/common/http/header_map_impl.h"

namespace Envoy {
namespace Extensions {
namespace HttpFilters {
namespace CacheCoalesce {

std::string CacheFilter::makeKey(const Http::RequestHeaderMap& headers) const {
  // Simple implementation - use Host|Path format
  // In production, you'd want to implement the configurable key_template_ logic
  const auto host = std::string(headers.getHostValue());
  const auto path = std::string(headers.getPathValue()); // includes query if present
  return host + "|" + path;
}

void CacheFilter::serveCachedResponse(const CacheEntry& entry) {
  decoder_callbacks_->sendLocalReply(
    Http::Code::OK,
    entry.body.toString(),
    [&entry](Http::ResponseHeaderMap& response_headers) {
      if (entry.headers) {
        Envoy::Http::ResponseHeaderMapImpl::copyFrom(response_headers, *entry.headers);
      }
      // Add cache hit indicator
      response_headers.addCopy(Http::LowerCaseString("x-cache"), "HIT");
    },
    absl::nullopt,
    "cache-hit"
  );
}

bool CacheFilter::isCacheable(const Http::ResponseHeaderMap& headers) const {
  // Simple cacheable check - only cache 200 OK responses
  // In production, you'd want more sophisticated logic based on Cache-Control, etc.
  auto status = Http::Utility::getResponseStatus(headers);
  return status == 200;
}

bool CacheFilter::isGetRequest(const Http::RequestHeaderMap& headers) const {
    const auto method = headers.getMethodValue();
    return method == "GET";
}

Http::FilterHeadersStatus CacheFilter::decodeHeaders(Http::RequestHeaderMap& headers, bool /*end_stream*/) {
  // Only handle GET requests for caching
  is_get_request_ = isGetRequest(headers);
  if (!is_get_request_) {
    return Http::FilterHeadersStatus::Continue;
  }

  host_ = std::string(headers.getHostValue());
  cache_key_ = makeKey(headers);

  // Step 1: Check if we have a cache hit
  if (auto cached_entry = store_.lookup(host_, cache_key_)) {
    serveCachedResponse(*cached_entry);
    return Http::FilterHeadersStatus::StopIteration;
  }

  // Step 2: Check if this request is already in-flight (request coalescing)
  auto* ring = store_.getRing(host_);
  if (ring) {
    auto existing_in_flight = ring->findInFlight(cache_key_);
    if (existing_in_flight) {
      // This is a coalesced request - join the existing in-flight request
      existing_in_flight->addWaiter(decoder_callbacks_);
      is_coalesced_request_ = true;
      return Http::FilterHeadersStatus::StopIteration;
    }
  }

  // Step 3: This is the first request for this key - create in-flight tracker
  auto* ring_for_creation = store_.getOrCreateRing(host_);
  if (ring_for_creation) {
    in_flight_request_ = ring_for_creation->findOrCreateInFlight(cache_key_);
  }

  // Let the request continue to upstream
  return Http::FilterHeadersStatus::Continue;
}

Http::FilterHeadersStatus CacheFilter::encodeHeaders(Http::ResponseHeaderMap& headers, bool end_stream) {
  // Only process if this is a GET request we're tracking
  if (!is_get_request_ || is_coalesced_request_) {
    return Http::FilterHeadersStatus::Continue;
  }

  // Check if response is cacheable
  if (!isCacheable(headers)) {
    // Not cacheable - clean up in-flight tracking
    if (in_flight_request_) {
      auto* ring = store_.getRing(host_);
      if (ring) {
        ring->completeInFlight(cache_key_, nullptr);
      }
    }
    return Http::FilterHeadersStatus::Continue;
  }

  // Add cache miss indicator
  headers.addCopy(Http::LowerCaseString("x-cache"), "MISS");

  // Handle in-flight request coalescing
  if (in_flight_request_) {
    in_flight_request_->streamHeaders(headers);
    
    if (end_stream) {
      // Headers-only response
      auto completed_entry = in_flight_request_->getCompletedEntry();
      if (completed_entry) {
        auto* ring = store_.getRing(host_);
        if (ring) {
          ring->completeInFlight(cache_key_, std::move(completed_entry));
        }
      }
    }
  } else {
    // Fallback: build entry for single request
    building_entry_ = std::make_unique<CacheEntry>();
    building_entry_->key = cache_key_;
    building_entry_->setHeaders(headers);
    
    if (end_stream) {
      store_.insert(host_, std::move(building_entry_));
    }
  }

  return Http::FilterHeadersStatus::Continue;
}

Http::FilterDataStatus CacheFilter::encodeData(Buffer::Instance& data, bool end_stream) {
  // Only process if this is a GET request we're tracking
  if (!is_get_request_ || is_coalesced_request_) {
    return Http::FilterDataStatus::Continue;
  }

  // Handle in-flight request coalescing
  if (in_flight_request_) {
    in_flight_request_->streamData(data, end_stream);
    
    if (end_stream) {
      // Response complete - cache the result
      auto completed_entry = in_flight_request_->getCompletedEntry();
      if (completed_entry) {
        auto* ring = store_.getRing(host_);
        if (ring) {
          ring->completeInFlight(cache_key_, std::move(completed_entry));
        }
      }
    }
  } else {
    // Fallback: build entry for single request
    if (building_entry_) {
      building_entry_->appendBody(data);
      
      if (end_stream) {
        store_.insert(host_, std::move(building_entry_));
      }
    }
  }

  return Http::FilterDataStatus::Continue;
}

} // namespace CacheCoalesce
} // namespace HttpFilters
} // namespace Extensions
} // namespace Envoy
