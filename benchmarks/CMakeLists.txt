find_package(benchmark CONFIG REQUIRED)
add_executable(usage_benchmark usage_benchmark.cpp)
aum_defaults(usage_benchmark)
target_link_libraries(usage_benchmark PRIVATE usage_core benchmark::benchmark_main unofficial::sqlite3::sqlite3)
