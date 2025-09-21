// cache_filter_factory.h
#pragma once

#include "envoy/server/filter_config.h"
#include "source/extensions/filters/http/common/factory_base.h"
#include "api/extensions/filters/http/cache_coalesce/v3/cache_coalesce.pb.h"
#include "cache_store.h"

namespace Envoy {
namespace Extensions {
namespace HttpFilters {
namespace CacheCoalesce {

class CacheFilterFactory 
  : public Common::FactoryBase<envoy::extensions::filters::http::cache_coalesce::v3::CacheCoalesceConfig> {
public:
  CacheFilterFactory() : FactoryBase("envoy.filters.http.cache_coalesce") {}

private:
  Http::FilterFactoryCb createFilterFactoryFromProtoTyped(
    const envoy::extensions::filters::http::cache_coalesce::v3::CacheCoalesceConfig& config,
    const std::string& stats_prefix,
    Server::Configuration::FactoryContext& context) override;
};

// Singleton cache store manager
class CacheStoreManager {
public:
  static CacheStoreManager& instance() {
    static CacheStoreManager instance;
    return instance;
  }
  
  CacheStore& getOrCreateStore(const std::string& config_key, 
                              size_t ring_buffer_size, 
                              std::chrono::seconds ttl) {
    std::lock_guard<std::mutex> lock(mu_);
    
    auto it = stores_.find(config_key);
    if (it != stores_.end()) {
      return *it->second;
    }
    
    auto store = std::make_unique<CacheStore>(ring_buffer_size, ttl);
    auto* ptr = store.get();
    stores_.emplace(config_key, std::move(store));
    return *ptr;
  }

private:
  std::mutex mu_;
  std::unordered_map<std::string, std::unique_ptr<CacheStore>> stores_;
};

DECLARE_FACTORY(CacheFilterFactory);

} // namespace CacheCoalesce
} // namespace HttpFilters
} // namespace Extensions
} // namespace Envoy
