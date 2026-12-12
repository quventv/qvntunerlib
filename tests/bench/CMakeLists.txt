# Micro-benchmarks that no test runs.
add_executable(qvn_bench_fan_out packet_fan_out_bench.cpp)
target_link_libraries(qvn_bench_fan_out PRIVATE qvn::application)
qvn_target_warnings(qvn_bench_fan_out)