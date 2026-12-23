# L3: fails if a finished language has text left untranslated (a new or changed English text
# not yet translated). Run by ctest:
#   cmake -DTS_FILES="a.ts;b.ts" -P check_translations.cmake
# After changing UI text: cmake --build build --target update_translations, then translate
# what is new (Qt Linguist, or the .ts file itself).
set(problems 0)
foreach(ts IN LISTS TS_FILES)
  file(READ "${ts}" text)
  string(REGEX MATCHALL "type=\"unfinished\"" left "${text}")
  list(LENGTH left count)
  string(REGEX MATCHALL "<message[ >]" all "${text}")
  list(LENGTH all total)
  if(total EQUAL 0)
    message(SEND_ERROR "${ts}: no texts at all (run the update_translations target)")
    math(EXPR problems "${problems} + 1")
  elseif(count GREATER 0)
    message(SEND_ERROR "${ts}: ${count} of ${total} texts untranslated")
    math(EXPR problems "${problems} + 1")
  else()
    message(STATUS "${ts}: all ${total} texts translated")
  endif()
endforeach()
if(problems GREATER 0)
  message(FATAL_ERROR "Untranslated text in ${problems} language(s)")
endif()
