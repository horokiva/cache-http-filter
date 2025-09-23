# Envoy Cache Coalesce Filter

A high-performance HTTP caching and request coalescing filter for Envoy Proxy that implements RAM-only caching with thundering herd protection.

[https://github.com/yourusername/envoy-cache-filter/actions/workflows/ci.yml/badge.svg)](https://github.com/yourusername/envoy-cache-filter/actions/workflows/ci.yml](https://github.com/envoyproxy/artwork/blob/main/PNG/Envoy_Logo_Final_PANTONE.png))

## Features

- **Ring Buffer Cache**: Fixed-capacity per-host caching with bounded memory usage
- **Request Coalescing**: Eliminates thundering herd problems by coalescing identical in-flight requests
- **Streaming Response**: Coalesced requests receive data in real-time as it arrives from upstream
- **Host Isolation**: Separate cache rings per host prevent cache pollution
- **TTL-based Expiration**: Configurable time-to-live for cached entries
- **Thread-Safe**: Concurrent request handling with minimal lock contention

## Quick Start

### Build

```bash
# Clone with submodules
git clone --recursive https://github.com/yourusername/envoy-cache-filter.git
cd envoy-cache-filter

# Build the project
./scripts/build.sh
```

### Test

```bash
# Run all tests
./scripts/test.sh

# Or run integration tests only
./test/integration_test.sh
```

### Run

```bash
# Start Envoy with cache filter
./bazel-bin/envoy -c test/test_config.yaml

# Test caching
curl -H "Host: httpbin.org" http://localhost:18080/get  # Cache miss
curl -H "Host: httpbin.org" http://localhost:18080/get  # Cache hit
```

## Architecture

### Core Components

```
┌─────────────────┐    ┌──────────────────┐    ┌─────────────────┐
│   CacheEntry    │    │   RingBuffer     │    │   CacheStore    │
│                 │    │                  │    │                 │
│ - Headers       │◄───┤ - Fixed capacity │◄───┤ - Host-based    │
│ - Body          │    │ - FIFO eviction  │    │ - Thread-safe   │
│ - TTL           │    │ - In-flight      │    │ - Unlimited     │
│ - Freshness     │    │   tracking       │    │   rings         │
└─────────────────┘    └──────────────────┘    └─────────────────┘
```

### Request Flow

1. **Cache Lookup**: Check if identical request exists in cache
2. **Cache Hit**: Serve cached response immediately
3. **Cache Miss**: Check if identical request is in-flight
4. **Request Coalescing**: Join existing in-flight request or create new one
5. **Streaming**: Stream response data to all coalesced requests as it arrives
6. **Caching**: Store completed response for future requests

### Request Coalescing Flow

```
Time: T0    Request A ──┐
Time: T1    Request B ──┼─► Upstream (only A goes)
Time: T2    Request C ──┘

Time: T3    Response ──┬─► Request A
                       ├─► Request B  (streamed)
                       └─► Request C  (streamed)

Time: T4    Cached for future requests
```

## Configuration

### Envoy Configuration

```yaml
http_filters:
- name: envoy.filters.http.cache_coalesce
  typed_config:
    "@type": type.googleapis.com/envoy.extensions.filters.http.cache_coalesce.v3.CacheCoalesceConfig
    ring_buffer_size: 256        # Entries per host
    ttl: 
      seconds: 600               # 10 minute TTL
    key_template: "%REQ(:AUTHORITY)%|%REQ(:PATH)%"
    max_body_size: 2097152       # 2MB max response size
    enable_coalescing: true      # Enable request coalescing
```

### Configuration Options

| Parameter | Description | Default |
|-----------|-------------|---------|
| `ring_buffer_size` | Max entries per host ring | Required |
| `ttl` | Cache entry time-to-live | Required |
| `key_template` | Cache key format | `%REQ(:AUTHORITY)%\|%REQ(:PATH)%` |
| `max_body_size` | Max cacheable response size | 1MB |
| `enable_coalescing` | Enable request coalescing | true |

## Design Decisions

### 1. Ring Buffer Architecture

**Decision**: Use fixed-capacity ring buffers per host rather than global LRU cache.

**Rationale**:
- **Bounded Memory**: Each ring has fixed size, preventing unbounded growth
- **Host Isolation**: Busy hosts can't evict other hosts' cache entries
- **Simple Eviction**: FIFO eviction is fast and predictable
- **Cache Locality**: Related requests (same host) stay together

**Trade-offs**:
- ✅ Predictable memory usage
- ✅ No complex eviction algorithms
- ✅ Host isolation prevents cross-contamination
- ❌ May evict popular items if ring is full
- ❌ No global optimization across hosts

### 2. Request Coalescing with Streaming

**Decision**: Stream response data to coalesced requests as it arrives rather than buffering.

**Rationale**:
- **Low Latency**: Clients start receiving data immediately
- **Memory Efficiency**: Don't buffer entire responses
- **Timeout Avoidance**: Prevents Envoy idle timeouts
- **Better UX**: Progressive loading for large responses

**Implementation**:
```cpp
void streamData(const Buffer::Instance& data, bool end_stream) {
  for (auto* callback : waiting_callbacks) {
    auto data_copy = std::make_unique<Buffer::OwnedImpl>();
    data_copy->add(data);
    callback->encodeData(*data_copy, end_stream);
  }
}
```

### 3. Thread Safety Model

**Decision**: Minimal locking with per-ring mutexes.

**Rationale**:
- **Scalability**: Rings can be accessed concurrently
- **Contention**: Lock only specific ring, not entire cache
- **Simplicity**: Straightforward mutex-based protection

**Lock Hierarchy**:
1. CacheStore mutex (for ring creation only)
2. RingBuffer mutex (for ring operations)
3. InFlightRequest mutex (for coalescing state)

### 4. Memory Management

**Decision**: Use Envoy's factory methods for header maps instead of standard allocators.

**Challenge Solved**:
```cpp
// ❌ This fails with Envoy's custom allocators
headers = std::make_unique<ResponseHeaderMapImpl>();

// ✅ This works with Envoy's memory management
headers = Http::ResponseHeaderMapImpl::create();
```

**Rationale**: Envoy uses custom memory allocators that don't work with standard `std::make_unique`.

## Production Considerations

### What Would Be Different in Production

#### 1. **Persistent Storage**
**Current**: RAM-only cache, lost on restart
**Production**: Add optional disk-backed storage
```cpp
class PersistentCacheStore : public CacheStore {
  void persistToDisk(const CacheEntry& entry);
  std::unique_ptr<CacheEntry> loadFromDisk(const std::string& key);
};
```

#### 2. **Advanced Cache Policies**
**Current**: Simple FIFO eviction
**Production**: LRU/LFU with hit counts
```cpp
struct CacheEntry {
  std::chrono::steady_clock::time_point last_accessed;
  uint64_t hit_count{0};
  uint32_t priority{0};
};
```

#### 3. **Comprehensive Metrics**
**Current**: Basic logging
**Production**: Full observability
```cpp
struct CacheMetrics {
  Counter cache_hits;
  Counter cache_misses;
  Counter coalesced_requests;
  Histogram response_times;
  Gauge memory_usage;
};
```

#### 4. **RFC 7234 Compliance**
**Current**: Simple TTL-based caching
**Production**: Full HTTP caching semantics
```cpp
bool isCacheable(const ResponseHeaderMap& headers) {
  // Check Cache-Control, ETag, Last-Modified, Vary
  // Handle conditional requests (If-None-Match, If-Modified-Since)
  // Respect no-cache, no-store, private directives
}
```

#### 5. **Watermark Buffer Handling**
**Current**: Limited flow control support
**Production**: Full watermark preservation
```cpp
class WatermarkAwareCoalescing {
  void trackClientWatermarks();
  void onlyAckWhenAllClientsReady();
  void handleBackpressure();
};
```

#### 6. **Configuration Validation**
**Current**: Basic proto validation
**Production**: Comprehensive validation
```cpp
void validateConfig(const CacheCoalesceConfig& config) {
  if (config.ring_buffer_size() == 0) 
    throw InvalidConfig("ring_buffer_size must be > 0");
  if (config.ttl().seconds() <= 0)
    throw InvalidConfig("ttl must be positive");
}
```

#### 7. **Security Features**
**Current**: No security considerations
**Production**: Security hardening
```cpp
class SecureCacheFilter {
  bool isRequestAuthorized(const RequestHeaderMap& headers);
  void sanitizeCacheKey(std::string& key);
  void preventCachePoison(const CacheEntry& entry);
};
```

### Performance Optimizations for Scale

#### 1. **Lock-Free Data Structures**
Replace mutexes with atomic operations for hot paths:
```cpp
std::atomic<uint64_t> cache_hits_{0};
std::atomic<size_t> write_pos_{0};
```

#### 2. **Memory Pool Allocation**
Pre-allocate cache entries to avoid allocation overhead:
```cpp
class CacheEntryPool {
  std::unique_ptr<CacheEntry> acquire();
  void release(std::unique_ptr<CacheEntry> entry);
};
```

#### 3. **Adaptive Ring Sizing**
Dynamically adjust ring sizes based on traffic patterns:
```cpp
void adaptRingSize(const std::string& host, double hit_ratio) {
  if (hit_ratio > 0.8) increaseRingSize(host);
  if (hit_ratio < 0.2) decreaseRingSize(host);
}
```

#### 4. **Compressed Storage**
Compress cached responses to save memory:
```cpp
void compressBody(Buffer::Instance& body) {
  // Use zlib/brotli compression for large responses
}
```

## Pros and Cons

### Advantages

#### ✅ **Simplicity**
- Easy to understand and maintain
- Minimal configuration required
- Straightforward debugging

#### ✅ **Bounded Resources**
- Fixed memory usage per host
- Predictable performance characteristics
- No memory leaks or unbounded growth

#### ✅ **Thundering Herd Protection**
- Eliminates duplicate upstream requests
- Maintains response streaming for UX
- Scales well under high concurrent load

#### ✅ **Host Isolation**
- Prevents cross-host cache pollution
- Natural partitioning for multi-tenant systems
- Independent cache policies per host

### Limitations

#### ❌ **Limited Cache Intelligence**
- No hit-based eviction (LRU/LFU)
- May evict popular items
- No global optimization

#### ❌ **No Persistence**
- Cache lost on restart
- Cold start performance impact
- No cross-instance sharing

#### ❌ **Basic HTTP Semantics**
- Ignores Cache-Control headers
- No conditional request support
- Limited RFC 7234 compliance

#### ❌ **Memory Overhead**
- Stores full responses in memory
- No compression
- Fixed allocation regardless of usage

#### ❌ **Limited Observability**
- Basic logging only
- No detailed metrics
- Difficult to tune without visibility

## Testing Strategy

### Unit Tests
- Individual component behavior
- Edge cases and error conditions
- Mock upstream responses

### Integration Tests
- End-to-end request flow
- Cache hit/miss scenarios
- Request coalescing behavior
- TTL expiration testing

### Performance Tests
- Concurrent request handling
- Memory usage under load
- Cache efficiency measurements

### Chaos Testing
- Upstream failures during coalescing
- Network partitions
- Memory pressure scenarios

## Deployment Strategy

### Rolling Deployment
1. Deploy to canary instances (10%)
2. Monitor cache hit rates and error rates
3. Gradually increase to 50%, then 100%
4. Rollback triggers: error rate > 0.1% or cache disabled

### Configuration Management
```yaml
# Conservative production settings
ring_buffer_size: 1000    # Larger for production traffic
ttl: { seconds: 3600 }    # 1 hour for production
max_body_size: 5242880    # 5MB for larger responses
```

### Monitoring and Alerting
- Cache hit ratio < 60% (investigate cache sizing)
- Memory usage > 80% (consider ring buffer tuning)
- Coalescing ratio < 20% during high load
- Error rate > 0.1% (potential filter issues)

## Future Enhancements

1. **Machine Learning Cache Policies**: Use ML to predict optimal cache entries
2. **Distributed Caching**: Share cache entries across Envoy instances
3. **Smart Prefetching**: Predictive content loading
4. **Content-Aware Caching**: Different policies for different content types
5. **Cache Warming**: Proactive cache population strategies

## Contributing

1. Fork the repository
2. Create feature branch: `git checkout -b feature/amazing-feature`
3. Commit changes: `git commit -m 'Add amazing feature'`
4. Push branch: `git push origin feature/amazing-feature`
5. Open Pull Request

### Development Setup

```bash
# Clone with submodules
git clone --recursive https://github.com/yourusername/envoy-cache-filter.git

# Install dependencies (Ubuntu)
sudo apt-get install -y curl jq bazel

# Build and test
./scripts/build.sh
./scripts/test.sh
```

## License

Apache License 2.0 - see [LICENSE](LICENSE) for details.

## Acknowledgments

- Envoy Proxy team for the extensible architecture
- HTTP/2 and HTTP/3 specifications for guidance on caching semantics
- Community feedback and testing

---

**Note**: This is a proof-of-concept implementation designed for educational purposes. For production use, additional testing, security review, and performance optimization would be required.
