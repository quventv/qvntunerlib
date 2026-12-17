# Spells out the characters that split a CMake list.
# Arguments: the text and the variable that receives the result.
function(list_safe_text text out)
    string(REPLACE "\r" "" text "${text}")
    string(REPLACE ";" "<semi>" text "${text}")
    string(REPLACE "[" "<lb>" text "${text}")
    string(REPLACE "]" "<rb>" text "${text}")
    set(${out} "${text}" PARENT_SCOPE)
endfunction()
