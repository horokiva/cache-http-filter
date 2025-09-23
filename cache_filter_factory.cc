// cache_filter_factory.cc
#include "cache_filter_factory.h"
#include "cache_filter.h"
#include "envoy/registry/registry.h"
#include "source/common/protobuf/utility.h"

namespace Envoy {
    namespace Extensions {
        namespace HttpFilters {
            namespace CacheCoalesce {

                absl::StatusOr<Http::FilterFactoryCb> CacheFilterFactory::createFilterFactoryFromProto(
                        const Protobuf::Message& proto_config,
                        const std::string& /*stats_prefix*/,
                        Server::Configuration::FactoryContext& /*context*/) {

                    // Cast the generic proto message to our specific config type
                    const auto& config = dynamic_cast<const envoy::extensions::filters::http::cache_coalesce::v3::CacheCoalesceConfig&>(proto_config);

                    // Convert protobuf duration to std::chrono
                    auto ttl_seconds = std::chrono::seconds(config.ttl().seconds());
                    if (config.ttl().nanos() > 0) {
                        ttl_seconds += std::chrono::seconds(config.ttl().nanos() / 1000000000);
                    }

                    // Get or create cache store for this configuration
                    std::string config_key = std::to_string(config.ring_buffer_size()) + "_" +
                                             std::to_string(ttl_seconds.count());

                    auto& store = CacheStoreManager::instance().getOrCreateStore(
                            config_key,
                            config.ring_buffer_size(),
                            ttl_seconds
                    );

                    // Use configured key template or default
                    std::string key_template = config.key_template().empty() ?
                                               "%REQ(:AUTHORITY)%|%REQ(:PATH)%" : config.key_template();

                    // Return factory callback that creates filter instances
                    return [&store, key_template](Http::FilterChainFactoryCallbacks& callbacks) -> void {
                        auto filter = std::make_shared<CacheFilter>(store, key_template);

                        // Add as both decoder and encoder filters
                        callbacks.addStreamDecoderFilter(filter);
                        callbacks.addStreamEncoderFilter(filter);
                    };
                }

// Register the factory
                REGISTER_FACTORY(CacheFilterFactory, Server::Configuration::NamedHttpFilterConfigFactory);

            } // namespace CacheCoalesce
        } // namespace HttpFilters
    } // namespace Extensions
} // namespace Envoy