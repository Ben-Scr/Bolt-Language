cmake_minimum_required(VERSION 3.21)
project(BoltCppWrapper LANGUAGES CXX)

# Keep C++ allocation, exception handling and the matching CRT inside the DLL.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

add_library(counter_impl STATIC native/Counter.cpp)
set_target_properties(counter_impl PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_features(counter_impl PUBLIC cxx_std_11)

add_library(bolt_counter SHARED native/counter_c.cpp)
set_target_properties(bolt_counter PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/lib"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/lib"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/lib")
target_compile_definitions(bolt_counter PRIVATE BOLT_COUNTER_EXPORTS)
target_link_libraries(bolt_counter PRIVATE counter_impl)
if(MINGW)
    set_target_properties(bolt_counter PROPERTIES IMPORT_PREFIX "" IMPORT_SUFFIX ".lib")
endif()

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    install(TARGETS bolt_counter RUNTIME DESTINATION native LIBRARY DESTINATION native ARCHIVE DESTINATION native)
    install(FILES consumer/bolt.proj consumer/README.md DESTINATION .)
    install(FILES consumer/src/Program.bolt DESTINATION src)
endif()
