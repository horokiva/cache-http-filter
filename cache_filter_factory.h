// cache_filter_factory.h
#pragma once

#include "envoy/server/filter_config.h"
#include "envoy/registry/registry.h"

// Include the generated proto header
#include "cache_coalesce.pb.h"

#include "cache_store.h"
#include <unordered_map>
#include <mutex>

namespace Envoy {
    namespace Extensions {
        namespace HttpFilters {
            namespace CacheCoalesce {

// Simplified factory - inherit directly from NamedHttpFilterConfigFactory
                class CacheFilterFactory : public Server::Configuration::NamedHttpFilterConfigFactory {
                public:
                    absl::StatusOr<Http::FilterFactoryCb> createFilterFactoryFromProto(
                            const Protobuf::Message& proto_config,
                            const std::string& stats_prefix,
                            Server::Configuration::FactoryContext& context) override;

                    ProtobufTypes::MessagePtr createEmptyConfigProto() override {
                        return std::make_unique<envoy::extensions::filters::http::cache_coalesce::v3::CacheCoalesceConfig>();
                    }

                    std::string name() const override {
                        return "envoy.filters.http.cache_coalesce";
                    }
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