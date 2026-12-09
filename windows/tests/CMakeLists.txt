add_executable(ChooseBrowserTests
    test_main.cpp
    test_smoke.cpp
    test_launch_kind.cpp
    test_popup_model.cpp
    test_link_history.cpp
    test_settings.cpp
)
target_link_libraries(ChooseBrowserTests PRIVATE ChooseBrowserCore)
add_test(NAME unit COMMAND ChooseBrowserTests)
