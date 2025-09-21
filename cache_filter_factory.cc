// cache_filter_factory.cc
#include "cache_filter_factory.h"
#include "cache_filter.h"
#include "envoy/registry/registry.h"

namespace Envoy {
namespace Extensions {
namespace HttpFilters {
namespace CacheCoalesce {

Http::FilterFactoryCb CacheFilterFactory::createFilterFactoryFromProtoTyped(
    const envoy::extensions::filters::http::cache_coalesce::v3::CacheCoalesceConfig& config,
    const std::string& /*stats_prefix*/,
    Server::Configuration::FactoryContext& /*context*/) {
  
  // Convert protobuf duration to std::chrono
  auto ttl_seconds = std::chrono::seconds(
    config.ttl().seconds() + (config.ttl().nanos() / 1000000000)
  );
  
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
    callbacks.addStreamFilter(filter);
  };
}

// Register the factory
REGISTER_FACTORY(CacheFilterFactory, Server::Configuration::NamedHttpFilterConfigFactory);

} // namespace CacheCoalesce
} // namespace HttpFilters
} // namespace Extensions
} // namespace Envoy
