cmake_minimum_required(VERSION 3.15)
project(MyPlayer VERSION 0.6.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 针对 MSVC 强制使用 UTF-8 编码
if(MSVC)
    add_compile_options(/utf-8)
endif()

set(FFMPEG_ROOT "F:/libs/ffmpeg-9.0.1-full_build-shared" CACHE PATH "FFmpeg shared build")
set(SDL2_ROOT "F:/libs/SDL2-devel-2.32.8-VC/SDL2-2.32.8" CACHE PATH "SDL2 development folder")
include_directories(
    "${FFMPEG_ROOT}/include"
    "${SDL2_ROOT}/include"
)

# ========== 全局库目录 ==========
link_directories(
    "${FFMPEG_ROOT}/lib"
    "${SDL2_ROOT}/lib/x64"
)

# ========== 命令行播放器 ==========
add_executable(my_player
    src/main.cpp
    src/MusicPlayer.cpp
)

target_link_libraries(my_player PRIVATE
    avformat
    avcodec
    avutil
    swresample
    SDL2
)

# ========== Qt 图形界面播放器（可选） ==========
# 安装 Qt SDK 后，CMake 会自动找到 Qt6 并生成 my_player_gui；
# 未安装 Qt 时只构建命令行版本，不影响现有功能。
find_package(Qt6 COMPONENTS Widgets Network Concurrent QUIET)

if(Qt6_FOUND)
    add_library(player_widgets STATIC
        src/MainWindow.cpp
        src/SongList.cpp
        src/MusicPlayer.cpp
        src/PlayerArt.cpp
        src/Track.cpp
        src/Recognition.cpp
    )
    target_include_directories(player_widgets PUBLIC src)
    target_link_libraries(player_widgets PUBLIC
        avformat
        avcodec
        avutil
        swresample
        SDL2
        Qt6::Widgets
        Qt6::Network
        Qt6::Concurrent
    )
    add_executable(my_player_gui WIN32 src/main_gui.cpp)
    target_link_libraries(my_player_gui PRIVATE player_widgets)
    option(PLAYER_TESTS "Build the headless playback and UI checks" OFF)
    if(PLAYER_TESTS)
        enable_testing()
        find_package(Qt6 REQUIRED COMPONENTS Test)
        add_executable(player_test tests/PlayerTest.cpp)
        target_link_libraries(player_test PRIVATE player_widgets Qt6::Test)
        add_test(NAME player_test COMMAND player_test)
    endif()

    if(WIN32)
        target_link_libraries(player_widgets PRIVATE dwmapi)
        get_target_property(qt_bin Qt6::qmake IMPORTED_LOCATION)
        get_filename_component(qt_bin "${qt_bin}" DIRECTORY)
        get_filename_component(compiler_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
        file(GLOB audio_dlls "${FFMPEG_ROOT}/bin/avcodec-*.dll"
            "${FFMPEG_ROOT}/bin/avformat-*.dll" "${FFMPEG_ROOT}/bin/avutil-*.dll"
            "${FFMPEG_ROOT}/bin/swresample-*.dll")
        list(APPEND audio_dlls "${SDL2_ROOT}/lib/x64/SDL2.dll")
        if(MINGW)
            list(APPEND audio_dlls "${compiler_bin}/libgcc_s_seh-1.dll"
                "${compiler_bin}/libstdc++-6.dll" "${compiler_bin}/libwinpthread-1.dll")
        endif()
        add_custom_command(TARGET my_player_gui POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${audio_dlls}
                "$<TARGET_FILE_DIR:my_player_gui>"
            COMMAND "${qt_bin}/windeployqt.exe" --no-translations --no-compiler-runtime
                "$<TARGET_FILE:my_player_gui>"
            VERBATIM)
        if(MINGW)
            include(cmake/WindowsPackage.cmake)
        endif()
        if(PLAYER_TESTS)
            add_dependencies(player_test my_player_gui)
            add_custom_command(TARGET player_test POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:Qt6::Test>"
                    "$<TARGET_FILE_DIR:player_test>"
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    "${qt_bin}/../plugins/platforms/qoffscreen.dll" "$<TARGET_FILE_DIR:player_test>/platforms"
                VERBATIM)
        endif()
    endif()
else()
    message(STATUS "Qt6 未找到，跳过图形界面目标 my_player_gui。")
endif()
