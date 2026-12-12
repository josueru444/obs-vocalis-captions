cmake_minimum_required(VERSION 3.28)
project(vocalis-unit-tests LANGUAGES CXX)

enable_testing()
find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Test)

foreach(vocalis_test publisher http_client)
    set(test_target vocalis-${vocalis_test}-tests)
    add_executable(${test_target}
        ${vocalis_test}_tests.cpp
        ../src/ui/http_client.cpp
        ../src/ui/twitch_subtitle_publisher.cpp)
    target_compile_features(${test_target} PRIVATE cxx_std_17)
    target_link_libraries(${test_target} PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::Test)
    if(WIN32)
        target_link_libraries(${test_target} PRIVATE winhttp ws2_32)
    endif()
    set_target_properties(${test_target} PROPERTIES AUTOMOC ON)
    add_test(NAME vocalis-${vocalis_test} COMMAND ${test_target})
endforeach()
