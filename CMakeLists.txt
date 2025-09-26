cmake_minimum_required(VERSION 3.20)
set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake")

project(ffmplay VERSION 0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)

set(CMAKE_INCLUDE_CURRENT_DIR ON)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

find_package(PkgConfig REQUIRED)
find_package(OpenCV REQUIRED)

# Find FFmpeg libraries using pkg-config
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET
        libavformat
        libavcodec
        libswresample
        libswscale
        libavutil
)

add_executable(${PROJECT_NAME}
        src/main.cpp
)

string(APPEND CMAKE_CXX_FLAGS " /utf-8")

# Include directories
target_include_directories(${PROJECT_NAME} PRIVATE 
    include
    src/player/ffmpeg
    ${FFMPEG_INCLUDE_DIRS}
)

# Link libraries
target_link_libraries(${PROJECT_NAME} PRIVATE
    PkgConfig::FFMPEG
    ${OpenCV_LIBS}
)


