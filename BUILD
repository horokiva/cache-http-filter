package(default_visibility = ["//visibility:public"])

load(
    "@envoy//bazel:envoy_build_system.bzl",
    "envoy_cc_binary",
    "envoy_cc_library",
    "envoy_cc_test",
)

# Protocol buffer
proto_library(
    name = "cache_coalesce_proto",
    srcs = ["cache_coalesce.proto"],
    deps = [
        "@com_google_protobuf//:duration_proto",
    ],
)

cc_proto_library(
    name = "cache_coalesce_cc_proto",
    deps = [":cache_coalesce_proto"],
)

# All-in-one library
envoy_cc_library(
    name = "cache_filter_all",
    srcs = [
        "cache_filter.cc",
        "cache_filter_factory.cc",
    ],
    hdrs = [
        "cache_entry.h",
        "in_flight_request.h", 
        "ring_buffer.h",
        "cache_store.h",
        "cache_filter.h",
        "cache_filter_factory.h",
    ],
    repository = "@envoy",
    deps = [
        ":cache_coalesce_cc_proto",
        "@envoy//envoy/http:filter_interface",
        "@envoy//envoy/http:codes_interface",
        "@envoy//envoy/http:header_map_interface",
        "@envoy//envoy/buffer:buffer_interface",
        "@envoy//envoy/server:filter_config_interface",
        "@envoy//source/common/http:header_map_lib",
        "@envoy//source/common/http:utility_lib",
        "@envoy//source/common/buffer:buffer_lib",
        "@envoy//source/extensions/filters/http/common:factory_base_lib",
        "@envoy//envoy/registry",
    ],
)

# Main extension target (ONLY define this once!)
envoy_cc_library(
    name = "config",
    repository = "@envoy",
    deps = [":cache_filter_all"],
)

# Binary
envoy_cc_binary(
    name = "envoy",
    repository = "@envoy",
    deps = [
        ":config",
        "@envoy//source/exe:envoy_main_entry_lib",
    ],
)

envoy_cc_test(
    name = "filter_integration_test",
    srcs = ["filter_integration_test.cc"],
    repository = "@envoy",
    deps = [
        ":config",
        "@envoy//test/integration:http_integration_lib",
    ],
)
