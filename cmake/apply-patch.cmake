# Applies PATCH to the git checkout this is run in, unless it is in there already.
set(apply git apply --ignore-whitespace)
execute_process(COMMAND ${apply} --reverse --check "${PATCH}" RESULT_VARIABLE missing OUTPUT_QUIET ERROR_QUIET)
if(missing)
    execute_process(COMMAND ${apply} "${PATCH}" RESULT_VARIABLE failed)
    if(failed)
        message(FATAL_ERROR "${PATCH} doesn't fit this version of JUCE.")
    endif()
endif()
