add_executable(ChooseBrowserTests
    test_main.cpp
    test_smoke.cpp
    test_launch_kind.cpp
)
target_link_libraries(ChooseBrowserTests PRIVATE ChooseBrowserCore)
add_test(NAME unit COMMAND ChooseBrowserTests)
