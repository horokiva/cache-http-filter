#!/bin/bash
# TBD: integration tests
# scripts/build.sh - Build script for cache filter project
set -e

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

echo -e "${GREEN}Building Cache Filter Project${NC}"

# Step 1: Clean previous build
echo -e "${YELLOW}Cleaning previous build...${NC}"
bazel clean

# Step 2: Build proto files
echo -e "${YELLOW}Building protobuf files...${NC}"
bazel build //:cache_coalesce_cc_proto
echo -e "${GREEN}✓ Proto files built successfully${NC}"

# Step 3: Build cache filter library
echo -e "${YELLOW}Building cache filter library...${NC}"
bazel build //:config
echo -e "${GREEN}✓ Cache filter library built successfully${NC}"

# Step 4: Build full Envoy binary
echo -e "${YELLOW}Building Envoy binary with cache filter...${NC}"
bazel build //:envoy
echo -e "${GREEN}✓ Envoy binary built successfully${NC}"

# Step 5: Run unit tests if they exist
echo -e "${YELLOW}Running unit tests...${NC}"
if bazel query 'tests(//test/...)' 2>/dev/null | grep -q .; then
    bazel test //test/...
    echo -e "${GREEN}✓ Unit tests passed${NC}"
else
    echo -e "${YELLOW}No unit tests found${NC}"
fi

echo -e "${GREEN}Build completed successfully!${NC}"
echo -e "Envoy binary: ./bazel-bin/envoy"
echo -e "Test config: test/test_config.yaml"
echo -e "Run tests: ./test/integration_test.sh"
