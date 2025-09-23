// cache_filter.h
#pragma once
#include "envoy/http/filter.h"
#include "envoy/http/header_map.h"
#include "source/common/http/utility.h"
#include "cache_store.h"

namespace Envoy {
    namespace Extensions {
        namespace HttpFilters {
            namespace CacheCoalesce {

                class CacheFilter : public Http::StreamDecoderFilter, public Http::StreamEncoderFilter {
                public:
                    CacheFilter(CacheStore& store, const std::string& key_template = "%REQ(:AUTHORITY)%|%REQ(:PATH)%")
                            : store_(store), key_template_(key_template) {}

                    // StreamDecoderFilter interface - request path
                    Http::FilterHeadersStatus decodeHeaders(Http::RequestHeaderMap& headers, bool end_stream) override;
                    Http::FilterDataStatus decodeData(Buffer::Instance&, bool) override {
                        return Http::FilterDataStatus::Continue;
                    }
                    Http::FilterTrailersStatus decodeTrailers(Http::RequestTrailerMap&) override {
                        return Http::FilterTrailersStatus::Continue;
                    }
                    void setDecoderFilterCallbacks(Http::StreamDecoderFilterCallbacks& callbacks) override {
                        decoder_callbacks_ = &callbacks;
                    }

                    // StreamEncoderFilter interface - response path
                    Http::FilterHeadersStatus encodeHeaders(Http::ResponseHeaderMap& headers, bool end_stream) override;
                    Http::FilterDataStatus encodeData(Buffer::Instance& data, bool end_stream) override;
                    Http::FilterTrailersStatus encodeTrailers(Http::ResponseTrailerMap&) override {
                        return Http::FilterTrailersStatus::Continue;
                    }
                    void setEncoderFilterCallbacks(Http::StreamEncoderFilterCallbacks& callbacks) override {
                        encoder_callbacks_ = &callbacks;
                    }

                    // REQUIRED: StreamFilter interface methods
                    void onDestroy() override {}  // Required pure virtual method

                    // REQUIRED: StreamEncoderFilter methods
                    Http::Filter1xxHeadersStatus encode1xxHeaders(Http::ResponseHeaderMap&) override {
                        return Http::Filter1xxHeadersStatus::Continue;
                    }

                    Http::FilterMetadataStatus encodeMetadata(Http::MetadataMap&) override {
                        return Http::FilterMetadataStatus::Continue;
                    }

                private:
                    // Generate cache key from request headers
                    std::string makeKey(const Http::RequestHeaderMap& headers) const;

                    // Serve cached response to client
                    void serveCachedResponse(const CacheEntry& entry);

                    // Check if response is cacheable
                    bool isCacheable(const Http::ResponseHeaderMap& headers) const;

                    // Check if request is GET
                    bool isGetRequest(const Http::RequestHeaderMap& headers) const;

                    CacheStore& store_;
                    std::string key_template_;

                    // Request state
                    std::string host_;
                    std::string cache_key_;
                    bool is_get_request_{false};
                    bool is_coalesced_request_{false};

                    // Filter callbacks
                    Http::StreamDecoderFilterCallbacks* decoder_callbacks_{nullptr};
                    Http::StreamEncoderFilterCallbacks* encoder_callbacks_{nullptr};

                    // In-flight request tracking for coalescing
                    std::shared_ptr<InFlightRequest> in_flight_request_;

                    // Building cache entry for cache miss
                    std::unique_ptr<CacheEntry> building_entry_;
                };

            } // namespace CacheCoalesce
        } // namespace HttpFilters
    } // namespace Extensions
} // namespace Envoy