# Every ctest of the macOS build leaves multicast out.
# A comment that names ctest is no call.
file(STRINGS "${SCRIPT}" lines REGEX "^[^#]*(^|[ \t])ctest[ \t]")
if(NOT lines)
    message(FATAL_ERROR "No ctest call in ${SCRIPT}.")
endif()
foreach(line IN LISTS lines)
    if(NOT line MATCHES "[ \t]-LE[ \t]+'\\^multicast\\$'([ \t]|$)")
        message(FATAL_ERROR "A ctest call of ${SCRIPT} runs the multicast cases: ${line}")
    endif()
endforeach()
