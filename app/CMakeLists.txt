cmake_minimum_required(VERSION 3.20)
project(T9Input LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_library(t9core src/T9Core.cpp src/Dictionary.cpp src/RimeEngine.cpp src/AdaptiveEngine.cpp)
target_include_directories(t9core PUBLIC include ../vendor/librime/src)
target_compile_definitions(t9core PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)

if(WIN32)
  add_executable(T9Input WIN32 src/main.cpp resources/T9Input.rc)
  target_link_libraries(T9Input PRIVATE t9core user32 shell32 gdi32 advapi32 ole32 oleaut32 uiautomationcore)
  target_compile_definitions(T9Input PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
  if(MSVC)
    target_compile_options(T9Input PRIVATE /O2 /GL /utf-8)
    target_link_options(T9Input PRIVATE /LTCG /OPT:REF /OPT:ICF)
  endif()
endif()

add_executable(t9core_tests tests/core_tests.cpp)
target_link_libraries(t9core_tests PRIVATE t9core)

add_executable(dictionary_builder tools/dictionary_builder.cpp)
target_link_libraries(dictionary_builder PRIVATE t9core)

enable_testing()
add_test(NAME t9core_tests COMMAND t9core_tests)
