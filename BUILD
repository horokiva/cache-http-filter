package(default_visibility = ["//visibility:public"])

load(
    "@envoy//bazel:envoy_build_system.bzl",
    "envoy_cc_binary",
    "envoy_cc_library",
    "envoy_cc_test",
)

envoy_cc_binary(
    name = "envoy",
    repository = "@envoy",
    deps = [
        ":config",
        "@envoy//source/exe:envoy_main_entry_lib",
    ],
)

# BUILD file for cache coalesce filter
load("@envoy//bazel:envoy_build_system.bzl", "envoy_cc_library", "envoy_proto_library")

proto_library(
    name = "cache_coalesce_proto",
    srcs = ["cache_coalesce.proto"],
    deps = [
        "@com_google_protobuf//:duration_proto",
        "@com_github_cncf_udpa//validate:validate_proto",
    ],
)

cc_proto_library(
    name = "cache_coalesce_cc_proto",
    deps = ["cache_coalesce.proto"],
)

envoy_cc_library(
    name = "cache_entry_lib",
    srcs = ["cache_entry.h"],
    hdrs = ["cache_entry.h"],
    deps = [
        "@envoy//include/envoy/http:header_map_interface",
        "@envoy//include/envoy/buffer:buffer_interface", 
        "@envoy//source/common/http:header_map_lib",
        "@envoy//source/common/buffer:buffer_lib",
    ],
)

envoy_cc_library(
    name = "in_flight_request_lib", 
    srcs = ["in_flight_request.h"],
    hdrs = ["in_flight_request.h"],
    deps = [
        ":cache_entry_lib",
        "@envoy//include/envoy/http:filter_interface",
    ],
)

envoy_cc_library(
    name = "ring_buffer_lib",
    srcs = ["ring_buffer.h"], 
    hdrs = ["ring_buffer.h"],
    deps = [
        ":cache_entry_lib",
        ":in_flight_request_lib",
    ],
)

envoy_cc_library(
    name = "cache_store_lib",
    srcs = ["cache_store.h"],
    hdrs = ["cache_store.h"], 
    deps = [
        ":ring_buffer_lib",
    ],
)

envoy_cc_library(
    name = "cache_filter_lib",
    srcs = ["cache_filter.cc"],
    hdrs = ["cache_filter.h"],
    deps = [
        ":cache_store_lib",
        "@envoy//include/envoy/http:filter_interface",
        "@envoy//include/envoy/http:codes_interface",
        "@envoy//source/common/http:utility_lib",
        "@envoy//source/common/http:header_map_lib",
    ],
)

envoy_cc_library(
    name = "cache_filter_factory_lib",
    srcs = ["cache_filter_factory.cc"],
    hdrs = ["cache_filter_factory.h"],
    deps = [
        ":cache_filter_lib",
        ":cache_coalesce_proto_cc_proto",
        "@envoy//include/envoy/server:filter_config_interface",
        "@envoy//source/extensions/filters/http/common:factory_base_lib",
        "@envoy//include/envoy/registry",
    ],
)

envoy_cc_library(
    name = "config",
    srcs = ["cache_filter_factory.cc"], 
    hdrs = [
        "cache_filter_factory.h",
        "cache_filter.h",
        "cache_store.h", 
        "ring_buffer.h",
        "in_flight_request.h",
        "cache_entry.h",
    ],
    deps = [
        ":cache_filter_factory_lib",
    ],
)
