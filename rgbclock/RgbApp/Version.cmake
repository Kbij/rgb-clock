# Wordt bij elke build uitgevoerd; Version.h wijzigt alleen als de versie wijzigt.
set(GIT_VERSION "onbekend")
set(GIT_DATE "onbekend")
find_package(Git QUIET)
if(GIT_FOUND)
    # Hash (of tag) van de commit; "-dirty" = gebouwd met niet-gecommitte wijzigingen
    execute_process(COMMAND ${GIT_EXECUTABLE} describe --tags --always --dirty
        WORKING_DIRECTORY ${SOURCE_DIR} RESULT_VARIABLE result
        OUTPUT_VARIABLE output OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(result EQUAL 0)
        set(GIT_VERSION "${output}")
        execute_process(COMMAND ${GIT_EXECUTABLE} log -1 --format=%cd --date=short
            WORKING_DIRECTORY ${SOURCE_DIR}
            OUTPUT_VARIABLE GIT_DATE OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    endif()
endif()
configure_file(${SOURCE_DIR}/src/Version.h.in ${OUTPUT} @ONLY)
