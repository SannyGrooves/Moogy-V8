# Measurement programs. They print Markdown and do not pass or fail.
foreach(tool AliasingReport ResamplerReport Benchmark)
    add_executable(${tool} ${tool}.cpp)
    target_link_libraries(${tool} PRIVATE synth_core)
    target_include_directories(${tool} PRIVATE ${PROJECT_SOURCE_DIR}/tests)
endforeach()
