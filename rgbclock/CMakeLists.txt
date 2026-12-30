cmake_minimum_required(VERSION 3.10)
#set( CMAKE_VERBOSE_MAKEFILE on )
project (RGBCLOCK)
message(STATUS "CMAKE platform: " ${RGBCLOCK_PLATFORM})

include(CheckCXXCompilerFlag)
CHECK_CXX_COMPILER_FLAG("-std=c++11" COMPILER_SUPPORTS_CXX11)
CHECK_CXX_COMPILER_FLAG("-std=c++0x" COMPILER_SUPPORTS_CXX0X)

if(COMPILER_SUPPORTS_CXX11)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -std=c++11")
elseif(COMPILER_SUPPORTS_CXX0X)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -std=c++0x")
else()
        message(STATUS "The compiler ${CMAKE_CXX_COMPILER} has no C++11 support. Please use a different C++ compiler.")
endif()

# Only a notice about mixing code of GCC 6 and older with newer code; here one compiler builds everything
if("${RGBCLOCK_PLATFORM}" STREQUAL "arm")
    add_compile_options(-Wno-psabi)
endif()

set (CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/bin-${RGBCLOCK_PLATFORM})
set (SYSROOT ${CMAKE_CURRENT_SOURCE_DIR}/libraries/sysroot-${RGBCLOCK_PLATFORM})
message(STATUS "Sysroot: " ${SYSROOT})
link_directories(${SYSROOT}/lib)

set(BUILD_STATIC_LIBS ON)

# Prevent overriding the parent project's compiler/linker
# settings on Windows
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)


add_subdirectory (./RgbLib)
add_subdirectory (./RgbApp)
add_subdirectory (./RgbTest)

