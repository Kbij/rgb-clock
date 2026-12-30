INCLUDE_DIRECTORIES( ./src )
INCLUDE_DIRECTORIES( ${SYSROOT}/include )
file(GLOB lib_SRC
    "./src/*.h"
    "./src/*.cpp"
    "./src/lib/*.h"
    "./src/lib/*.cpp"
)
add_library (RgbClockLib ${lib_SRC})
target_include_directories(RgbClockLib PUBLIC ./src )
target_link_libraries (RgbClockLib glog)
target_link_libraries (RgbClockLib gflags)
target_link_libraries (RgbClockLib tinyxml2)
target_link_libraries (RgbClockLib jsoncpp)


# Op de pc is er geen klok aangesloten: gebruik een gesimuleerde I2C-bus
if("${RGBCLOCK_PLATFORM}" STREQUAL "x86")
    target_compile_definitions(RgbClockLib PUBLIC HOSTBUILD)
endif()
