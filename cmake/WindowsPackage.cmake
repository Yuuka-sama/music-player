# Keep build products, test recordings and the user's library out of releases.
set(runtime_dir "$<TARGET_FILE_DIR:my_player_gui>")
install(TARGETS my_player_gui RUNTIME DESTINATION .)
install(FILES ${audio_dlls}
    "${runtime_dir}/Qt6Core.dll"
    "${runtime_dir}/Qt6Gui.dll"
    "${runtime_dir}/Qt6Widgets.dll"
    "${runtime_dir}/Qt6Network.dll"
    "$<TARGET_FILE:Qt6::Concurrent>"
    DESTINATION .)
foreach(plugin IN ITEMS platforms/qwindows styles/qmodernwindowsstyle
        imageformats/qjpeg imageformats/qgif imageformats/qico
        networkinformation/qnetworklistmanager tls/qcertonlybackend tls/qschannelbackend)
    get_filename_component(folder "${plugin}" DIRECTORY)
    install(FILES "${runtime_dir}/${plugin}.dll" DESTINATION "${folder}")
endforeach()

install(FILES README.md DESTINATION .)
install(FILES "${FFMPEG_ROOT}/LICENSE" "${FFMPEG_ROOT}/README.txt" DESTINATION licenses/FFmpeg)
install(FILES "${SDL2_ROOT}/LICENSE.txt" DESTINATION licenses/SDL2)
set(QT_LICENSES_DIR "${qt_bin}/../../../Licenses" CACHE PATH "Qt installer license directory")
install(FILES "${QT_LICENSES_DIR}/LICENSE" DESTINATION licenses/Qt)
set(mingw_notices "${compiler_bin}/../licenses")
install(FILES "${mingw_notices}/gcc/COPYING3" "${mingw_notices}/gcc/COPYING.RUNTIME"
        "${mingw_notices}/mingw-w64/COPYING.MinGW-w64-runtime.txt" DESTINATION licenses/MinGW)
install(FILES "${mingw_notices}/winpthreads/COPYING" DESTINATION licenses/MinGW/winpthreads)

set(CPACK_GENERATOR ZIP)
set(CPACK_PACKAGE_FILE_NAME "MyPlayer-${PROJECT_VERSION}-windows-x64")
set(CPACK_PACKAGE_DIRECTORY "${CMAKE_SOURCE_DIR}/dist")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
include(CPack)
