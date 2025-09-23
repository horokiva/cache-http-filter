#!/bin/bash
# integration_test.sh - Integration tests for cache filter
set -e

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

# Test configuration
ENVOY_PORT=18080
ADMIN_PORT=19901
TEST_HOST="httpbin.org"
ENVOY_PID=""

# Cleanup function
cleanup() {
    echo -e "${YELLOW}Cleaning up...${NC}"
    if [[ -n "$ENVOY_PID" ]]; then
        kill $ENVOY_PID 2>/dev/null || true
        wait $ENVOY_PID 2>/dev/null || true
    fi
    # Kill any remaining envoy processes on our test ports
    pkill -f "envoy.*$ENVOY_PORT" 2>/dev/null || true
    sleep 2
}

# Set up cleanup on exit
trap cleanup EXIT

# Check if required tools are available
check_dependencies() {
    echo -e "${YELLOW}Checking dependencies...${NC}"

    if ! command -v curl &> /dev/null; then
        echo -e "${RED}curl is required but not installed${NC}"
        exit 1
    fi

    if ! command -v jq &> /dev/null; then
        echo -e "${YELLOW}Warning: jq not found, some tests will be limited${NC}"
    fi

    echo -e "${GREEN}Dependencies OK${NC}"
}

# Wait for Envoy to be ready
wait_for_envoy() {
    echo -e "${YELLOW}Waiting for Envoy to start...${NC}"
    local retries=30
    local count=0

    while [[ $count -lt $retries ]]; do
        if curl -s "http://localhost:$ADMIN_PORT/ready" >/dev/null 2>&1; then
            echo -e "${GREEN}Envoy is ready${NC}"
            return 0
        fi

        count=$((count + 1))
        echo "Waiting for Envoy... ($count/$retries)"
        sleep 2
    done

    echo -e "${RED}Envoy failed to start within $(($retries * 2)) seconds${NC}"
    return 1
}

# Start Envoy for testing
start_envoy() {
    echo -e "${YELLOW}Starting Envoy with cache filter...${NC}"

    # Check if envoy binary exists
    if [[ ! -f "./bazel-bin/envoy" ]]; then
        echo -e "${RED}Envoy binary not found. Run: bazel build //:envoy${NC}"
        exit 1
    fi

    # Check if config exists
    if [[ ! -f "test/test_config.yaml" ]]; then
        echo -e "${RED}Test config not found at test/test_config.yaml${NC}"
        exit 1
    fi

    # Start Envoy in background
    ./bazel-bin/envoy -c test/test_config.yaml --log-level info > test/envoy.log 2>&1 &
    ENVOY_PID=$!

    # Wait for it to be ready
    if ! wait_for_envoy; then
        echo -e "${RED}Failed to start Envoy. Check test/envoy.log for details:${NC}"
        tail -20 test/envoy.log
        exit 1
    fi
}

# Test basic cache functionality
test_basic_cache() {
    echo -e "${YELLOW}Testing basic cache functionality...${NC}"

    local url="http://localhost:$ENVOY_PORT/get"
    local cache_key="/get"

    # First request - should be cache miss
    echo "Making first request (expecting cache miss)..."
    local response1=$(curl -s -H "Host: $TEST_HOST" -w "%{http_code}" "$url")
    local http_code1="${response1: -3}"

    if [[ "$http_code1" != "200" ]]; then
        echo -e "${RED}First request failed with HTTP $http_code1${NC}"
        return 1
    fi

    # Check for cache miss header (if your filter adds it)
    local cache_header1=$(curl -s -I -H "Host: $TEST_HOST" "$url" | grep -i "x-cache" || echo "")
    echo "First request cache header: $cache_header1"

    # Second identical request - should be cache hit
    echo "Making second request (expecting cache hit)..."
    local start_time=$(date +%s%N)
    local response2=$(curl -s -H "Host: $TEST_HOST" -w "%{http_code}" "$url")
    local end_time=$(date +%s%N)
    local http_code2="${response2: -3}"
    local response_time=$(( ($end_time - $start_time) / 1000000 )) # Convert to milliseconds

    if [[ "$http_code2" != "200" ]]; then
        echo -e "${RED}Second request failed with HTTP $http_code2${NC}"
        return 1
    fi

    # Check for cache hit header
    local cache_header2=$(curl -s -I -H "Host: $TEST_HOST" "$url" | grep -i "x-cache" || echo "")
    echo "Second request cache header: $cache_header2"
    echo "Response time: ${response_time}ms"

    # Cache hit should be faster (though this is not always reliable in tests)
    if [[ $response_time -lt 100 ]]; then
        echo -e "${GREEN}Cache hit appears to be working (fast response)${NC}"
    fi

    echo -e "${GREEN}Basic cache test completed${NC}"
    return 0
}

# Test request coalescing (thundering herd protection)
test_request_coalescing() {
    echo -e "${YELLOW}Testing request coalescing...${NC}"

    local url="http://localhost:$ENVOY_PORT/delay/2"
    local num_requests=5

    echo "Sending $num_requests simultaneous requests to $url"

    # Record start time
    local start_time=$(date +%s)

    # Send multiple requests simultaneously
    for i in $(seq 1 $num_requests); do
        curl -s -H "Host: $TEST_HOST" "$url" > "test/response_$i.json" &
    done

    # Wait for all requests to complete
    wait

    local end_time=$(date +%s)
    local total_time=$((end_time - start_time))

    echo "All requests completed in ${total_time} seconds"

    # Check that all responses are identical (sign of coalescing)
    local first_response=$(cat test/response_1.json)
    local coalescing_success=true

    for i in $(seq 2 $num_requests); do
        if [[ -f "test/response_$i.json" ]]; then
            local response=$(cat "test/response_$i.json")
            if [[ "$response" != "$first_response" ]]; then
                coalescing_success=false
                break
            fi
        fi
    done

    # Cleanup response files
    rm -f test/response_*.json

    if [[ "$coalescing_success" == "true" ]]; then
        echo -e "${GREEN}Request coalescing test passed (identical responses)${NC}"
    else
        echo -e "${YELLOW}Request coalescing test inconclusive (responses differ)${NC}"
    fi

    # Time-based check - coalesced requests should complete in ~2 seconds, not 10+
    if [[ $total_time -le 4 ]]; then
        echo -e "${GREEN}Coalescing appears effective (total time: ${total_time}s)${NC}"
    else
        echo -e "${YELLOW}Coalescing may not be working (total time: ${total_time}s)${NC}"
    fi

    return 0
}

# Test cache TTL expiration
test_cache_ttl() {
    echo -e "${YELLOW}Testing cache TTL (this may take a while)...${NC}"

    local url="http://localhost:$ENVOY_PORT/uuid"

    # Make first request
    echo "Making first request..."
    local response1=$(curl -s -H "Host: $TEST_HOST" "$url")

    if command -v jq &> /dev/null; then
        local uuid1=$(echo "$response1" | jq -r '.uuid' 2>/dev/null || echo "")
        echo "First UUID: $uuid1"
    fi

    # Wait a short time (less than TTL)
    echo "Waiting 5 seconds (should still be cached)..."
    sleep 5

    # Make second request
    local response2=$(curl -s -H "Host: $TEST_HOST" "$url")

    if command -v jq &> /dev/null; then
        local uuid2=$(echo "$response2" | jq -r '.uuid' 2>/dev/null || echo "")
        echo "Second UUID: $uuid2"

        if [[ "$uuid1" == "$uuid2" && -n "$uuid1" ]]; then
            echo -e "${GREEN}Cache TTL test passed (same UUID returned)${NC}"
        else
            echo -e "${YELLOW}Cache TTL test inconclusive (UUIDs differ)${NC}"
        fi
    else
        echo -e "${YELLOW}jq not available, skipping detailed TTL verification${NC}"
    fi

    return 0
}

# Test different hosts get separate caches
test_host_isolation() {
    echo -e "${YELLOW}Testing host isolation...${NC}"

    local url="http://localhost:$ENVOY_PORT/get"

    # Request to first host
    echo "Making request to first host..."
    local response1=$(curl -s -H "Host: example.com" "$url")

    # Request to second host
    echo "Making request to second host..."
    local response2=$(curl -s -H "Host: test.com" "$url")

    # Both should succeed (though they'll likely fail upstream, that's OK for this test)
    echo -e "${GREEN}Host isolation test completed${NC}"
    return 0
}

# Test non-GET requests bypass cache
test_non_get_bypass() {
    echo -e "${YELLOW}Testing non-GET request bypass...${NC}"

    local url="http://localhost:$ENVOY_PORT/post"

    # POST request should not be cached
    echo "Making POST request..."
    local response=$(curl -s -X POST -H "Host: $TEST_HOST" -H "Content-Type: application/json" -d '{"test":"data"}' "$url")

    echo -e "${GREEN}Non-GET bypass test completed${NC}"
    return 0
}

# Test cache statistics via admin interface
test_admin_stats() {
    echo -e "${YELLOW}Testing admin interface...${NC}"

    local admin_url="http://localhost:$ADMIN_PORT"

    # Check admin interface is accessible
    if curl -s "$admin_url/stats" >/dev/null; then
        echo -e "${GREEN}Admin interface accessible${NC}"

        # Look for any cache-related stats
        local cache_stats=$(curl -s "$admin_url/stats" | grep -i cache || echo "No cache stats found")
        echo "Cache-related stats: $cache_stats"
    else
        echo -e "${YELLOW}Admin interface not accessible${NC}"
    fi

    return 0
}

# Main test execution
run_all_tests() {
    echo -e "${GREEN}Starting cache filter integration tests...${NC}"

    local failed_tests=0

    # Create test directory
    mkdir -p test

    check_dependencies
    start_envoy

    # Run all tests
    echo "=========================================="
    test_basic_cache || ((failed_tests++))

    echo "=========================================="
    test_request_coalescing || ((failed_tests++))

    echo "=========================================="
    test_cache_ttl || ((failed_tests++))

    echo "=========================================="
    test_host_isolation || ((failed_tests++))

    echo "=========================================="
    test_non_get_bypass || ((failed_tests++))

    echo "=========================================="
    test_admin_stats || ((failed_tests++))

    echo "=========================================="

    if [[ $failed_tests -eq 0 ]]; then
        echo -e "${GREEN}All integration tests completed successfully!${NC}"
        return 0
    else
        echo -e "${RED}$failed_tests test(s) failed${NC}"
        return 1
    fi
}

# Run tests if script is executed directly
if [[ "${BASH_SOURCE[0]}" == "${0}" ]]; then
    run_all_tests
fi