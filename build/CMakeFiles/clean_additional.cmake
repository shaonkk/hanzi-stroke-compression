# Additional clean files
cmake_minimum_required(VERSION 3.16)

if("${CONFIG}" STREQUAL "" OR "${CONFIG}" STREQUAL "Release")
  file(REMOVE_RECURSE
  "CMakeFiles\\hzip_autogen.dir\\AutogenUsed.txt"
  "CMakeFiles\\hzip_autogen.dir\\ParseCache.txt"
  "hzip_autogen"
  )
endif()
