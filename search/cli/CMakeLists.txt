add_executable(cli
    src/main.cpp
    src/index_command.cpp
    src/search_command.cpp
    src/study_command.cpp
    src/benchmark_commands.cpp
    src/zipf_command.cpp
)
target_include_directories(cli PRIVATE include)
target_link_libraries(cli PRIVATE boolean_search_cli search_analysis)
