INCLUDE_DIRECTORIES( ./src )
INCLUDE_DIRECTORIES( ${SYSROOT}/include )
file(GLOB app_SRC
    "./src/*.h"
    "./src/*.cpp"
)
add_executable (RgbClock ${app_SRC})

# Versie uit git, voor --version en de log
add_custom_target(RgbClockVersion
    COMMAND ${CMAKE_COMMAND}
        -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
        -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/generated/Version.h
        -DPLATFORM=${RGBCLOCK_PLATFORM}
        -DBUILD_TYPE=${CMAKE_BUILD_TYPE}
        "-DCOMPILER=${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}"
        -P ${CMAKE_CURRENT_SOURCE_DIR}/Version.cmake
    BYPRODUCTS ${CMAKE_CURRENT_BINARY_DIR}/generated/Version.h
    VERBATIM)
add_dependencies(RgbClock RgbClockVersion)
target_include_directories(RgbClock PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)

target_link_libraries (RgbClock RgbClockLib)
target_link_libraries (RgbClock pthread)
target_link_libraries (RgbClock rt)

#if("${RGBCLOCK_PLATFORM}" STREQUAL "arm")
#    add_custom_command(TARGET RgbClock POST_BUILD COMMAND scp $<TARGET_FILE:RgbClock> pi@motioncam.lan:/home/pi )
#
#endif()    





