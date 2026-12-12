# copy_if_admin.cmake
# Attempts to copy SRC to DST directory. If permission denied, it does not fail the build.
if(DEFINED SRC AND DEFINED DST)
    if(EXISTS "${SRC}")
        if(IS_DIRECTORY "${SRC}")
            execute_process(
                COMMAND ${CMAKE_COMMAND} -E copy_directory "${SRC}" "${DST}"
                RESULT_VARIABLE res
                OUTPUT_QUIET
                ERROR_QUIET
            )
        else()
            execute_process(
                COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SRC}" "${DST}/"
                RESULT_VARIABLE res
                OUTPUT_QUIET
                ERROR_QUIET
            )
        endif()
    endif()
endif()
