cmake_minimum_required(VERSION 3.16)
project(hzip LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Win32 原生 GUI（无 Qt 依赖），生成单个 exe
add_executable(hzip WIN32
    src/main.cpp
    src/mainwindow.cpp
    src/compressor.cpp
    src/huffman.cpp
    src/bitstream.cpp
    src/stroke_table.cpp
    hzip.rc
    hzip.ico
    hzip_file.ico
)

target_compile_definitions(hzip PRIVATE UNICODE _UNICODE)
target_include_directories(hzip PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(hzip gdiplus uuid comctl32 comdlg32 shell32 gdi32 user32 advapi32)

if(MINGW)
    set_source_files_properties(hzip.rc PROPERTIES COMPILE_FLAGS "-I${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_options(hzip PRIVATE -static -static-libgcc -static-libstdc++)
elseif(MSVC)
    target_compile_options(hzip PRIVATE /utf-8)
endif()
