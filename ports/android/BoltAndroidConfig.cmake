if(TARGET Bolt::Interpreter)
    return()
endif()
get_filename_component(_bolt_sdk "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(_bolt_archive "${_bolt_sdk}/lib/${CMAKE_ANDROID_ARCH_ABI}/libBoltInterpreter.a")
if(NOT EXISTS "${_bolt_archive}")
    message(FATAL_ERROR "No Bolt interpreter archive for the selected Android ABI: ${_bolt_archive}")
endif()
add_library(Bolt::Interpreter STATIC IMPORTED)
set_target_properties(Bolt::Interpreter PROPERTIES
    IMPORTED_LOCATION "${_bolt_archive}"
    INTERFACE_INCLUDE_DIRECTORIES "${_bolt_sdk}/include"
    IMPORTED_LINK_INTERFACE_LANGUAGES CXX
    INTERFACE_LINK_LIBRARIES "${CMAKE_DL_LIBS}")
unset(_bolt_sdk)
unset(_bolt_archive)
