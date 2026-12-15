# The Qt Quick window (option DS_STUDIO_GUI). It plays in-process through ds_studio_playback: no helper binaries.
qt_standard_project_setup(REQUIRES 6.5)

# Not ds_studio_gui: Qt turns the app target ds-studio-gui into that name for the files it generates, and the
# two collide under Visual Studio with CMake older than 4.4.
qt_add_library(ds_studio_controller STATIC StudioController.cpp StudioController.h SongNames.cpp SongNames.h)
target_include_directories(ds_studio_controller PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# Qt's `slots` and `signals` macros would collide with ordinary C++ names in the core headers.
target_compile_definitions(ds_studio_controller PUBLIC QT_NO_KEYWORDS)
target_link_libraries(ds_studio_controller PUBLIC ds_studio_playback ds_studio_export Qt6::Core Qt6::Widgets)
ds_studio_configure(ds_studio_controller)

# Song names (docs/SONG_NAMES.md): every song-names/*.json of the source tree is compiled in as :/song-names.
# Adding or removing a file there re-runs CMake by itself; with none, the app simply has no built-in names.
file(GLOB DS_STUDIO_SONG_NAMES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/song-names/*.json")
if(DS_STUDIO_SONG_NAMES)
    qt_add_resources(ds_studio_controller song_names PREFIX "/song-names" BASE "${PROJECT_SOURCE_DIR}/song-names"
                     FILES ${DS_STUDIO_SONG_NAMES})
endif()

qt_add_executable(ds-studio-gui WIN32 MACOSX_BUNDLE main.cpp)
set_target_properties(ds-studio-gui PROPERTIES
    OUTPUT_NAME "Nitro Sound Studio"
    MACOSX_BUNDLE_BUNDLE_NAME "Nitro Sound Studio"
    MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.bloomy52.ntrsndstudio")
qt_add_resources(ds-studio-gui app_icon PREFIX "/icons" BASE "${CMAKE_CURRENT_SOURCE_DIR}/icons"
                 FILES icons/ds-studio.png)
if(APPLE)
    enable_language(OBJCXX)
    target_sources(ds-studio-gui PRIVATE MacMediaControls.mm)
    set_target_properties(ds-studio-gui PROPERTIES OBJCXX_STANDARD 17 OBJCXX_STANDARD_REQUIRED ON)
    set_source_files_properties(MacMediaControls.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(ds-studio-gui PRIVATE "-framework MediaPlayer")
    set_source_files_properties(DSStudio.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(ds-studio-gui PRIVATE DSStudio.icns)
    set_target_properties(ds-studio-gui PROPERTIES MACOSX_BUNDLE_ICON_FILE "DSStudio.icns")
elseif(WIN32)
    enable_language(RC)
    target_sources(ds-studio-gui PRIVATE DSStudio.rc)
endif()
qt_add_qml_module(ds-studio-gui
    URI DSStudio
    VERSION 1.0
    QML_FILES Studio.qml PianoRoll.qml Waveform.qml
    SOURCES PianoRollView.h PianoRollView.cpp)
target_link_libraries(ds-studio-gui PRIVATE ds_studio_controller Qt6::Gui Qt6::Qml Qt6::Quick)
if(DS_STUDIO_SANITIZERS)
    target_link_options(ds-studio-gui PRIVATE -fsanitize=address,undefined)
endif()
# Documents every package carries beside the programs (THIRD_PARTY_NOTICES.md explains them):
#   README.md, LICENSE (GPL-3.0), THIRD_PARTY_NOTICES.md
#   licenses/           the licenses of bundled and adapted third-party code, Qt's included
set(DS_STUDIO_PKG_DOCS "${PROJECT_SOURCE_DIR}/README.md" "${PROJECT_SOURCE_DIR}/LICENSE"
    "${PROJECT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md")
function(ds_studio_install_docs)
    install(FILES ${DS_STUDIO_PKG_DOCS} DESTINATION .)
    install(FILES "${PROJECT_SOURCE_DIR}/third_party/miniaudio/LICENSE" DESTINATION licenses
            RENAME miniaudio-LICENSE.txt)
    install(FILES "${PROJECT_SOURCE_DIR}/src/sdatxtract-LICENSE.md" DESTINATION licenses
            RENAME sdatxtract-LICENSE.md)
    install(FILES "${PROJECT_SOURCE_DIR}/third_party/licenses/LGPL-3.0.txt" DESTINATION licenses
            RENAME Qt-LGPL-3.0.txt)
endfunction()

# Windows: `cmake --build --preset windows-package` (or `cmake --install build/windows --config Release`)
# puts the whole package in out/, laid out so the folder people open is tidy:
#   out/Nitro Sound Studio.exe   a small launcher, the one program to find
#   out/runtime/                 the window, its Qt libraries, plugins and QML modules
#   out/cli/                     ntrsnd-studio.exe, the command-line tools
if(WIN32)
    add_executable(ds-launcher WIN32 launcher.cpp DSStudio.rc)
    # The launcher is plain Win32: link the C runtime statically so it starts without the Visual C++ Redistributable.
    set_target_properties(ds-launcher PROPERTIES OUTPUT_NAME "Nitro Sound Studio Launcher"
        MSVC_RUNTIME_LIBRARY "MultiThreaded")
    set(DS_STUDIO_RUNTIME_DIR runtime)
    install(TARGETS ds-studio-gui RUNTIME DESTINATION ${DS_STUDIO_RUNTIME_DIR})
    install(PROGRAMS $<TARGET_FILE:ds-launcher> DESTINATION . RENAME "Nitro Sound Studio.exe")
    install(TARGETS ds-studio RUNTIME DESTINATION cli)
    ds_studio_install_docs()
    # The window and the CLI use the dynamic MSVC runtime (Qt requires it): put its DLLs beside each, so the
    # package runs without the Visual C++ Redistributable installed.
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP TRUE)
    include(InstallRequiredSystemLibraries)
    install(FILES ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS} DESTINATION ${DS_STUDIO_RUNTIME_DIR})
    install(FILES ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS} DESTINATION cli)
    qt_generate_deploy_qml_app_script(TARGET ds-studio-gui OUTPUT_SCRIPT DS_STUDIO_DEPLOY_SCRIPT
        NO_UNSUPPORTED_PLATFORM_ERROR NO_TRANSLATIONS)
    # Qt's deploy script defaults to <prefix>/bin, plugins and qml; deploy into runtime/ beside the exe instead.
    install(CODE "
        set(QT_DEPLOY_BIN_DIR \"${DS_STUDIO_RUNTIME_DIR}\")
        set(QT_DEPLOY_LIB_DIR \"${DS_STUDIO_RUNTIME_DIR}\")
        set(QT_DEPLOY_PLUGINS_DIR \"${DS_STUDIO_RUNTIME_DIR}/plugins\")
        set(QT_DEPLOY_QML_DIR \"${DS_STUDIO_RUNTIME_DIR}/qml\")")
    install(SCRIPT "${DS_STUDIO_DEPLOY_SCRIPT}")
    install(CODE "
        set(PKG_ROOT \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${DS_STUDIO_RUNTIME_DIR}\")
        set(CMAKE_CXX_COMPILER \"${CMAKE_CXX_COMPILER}\")
        include(\"${CMAKE_CURRENT_SOURCE_DIR}/package_win.cmake\")")
    add_custom_target(package-gui
        # Clear only what the package owns: the prefix may be a folder with other things in it.
        COMMAND ${CMAKE_COMMAND} -E rm -rf "${CMAKE_INSTALL_PREFIX}/${DS_STUDIO_RUNTIME_DIR}" "${CMAKE_INSTALL_PREFIX}/cli"
                "${CMAKE_INSTALL_PREFIX}/Nitro Sound Studio.exe" "${CMAKE_INSTALL_PREFIX}/README.md"
                "${CMAKE_INSTALL_PREFIX}/LICENSE" "${CMAKE_INSTALL_PREFIX}/THIRD_PARTY_NOTICES.md"
                "${CMAKE_INSTALL_PREFIX}/licenses"
        COMMAND ${CMAKE_COMMAND} --install "${CMAKE_BINARY_DIR}" --config $<CONFIG>
        DEPENDS ds-studio-gui ds-launcher ds-studio
        COMMENT "Packaging Nitro Sound Studio into ${CMAKE_INSTALL_PREFIX}"
        VERBATIM)
endif()

# macOS: `cmake --build build/release --target package-gui` (or `cmake --install build/release`) puts the package in out/:
#   out/Nitro Sound Studio.app   the window, with Qt's frameworks, plugins and QML modules inside the bundle
#   out/cli/ntrsnd-studio        the command-line tools
if(APPLE)
    install(TARGETS ds-studio-gui BUNDLE DESTINATION .)
    install(TARGETS ds-studio RUNTIME DESTINATION cli)
    ds_studio_install_docs()
    # Qt's own deploy script hands macdeployqt relative plugin paths that it cannot resolve: call the tool directly,
    # with the QML modules the window imports (package_mac.cmake copies them from Qt's QML folder).
    get_target_property(DS_STUDIO_MACDEPLOYQT Qt6::macdeployqt IMPORTED_LOCATION)
    install(CODE "
        set(MACDEPLOYQT \"${DS_STUDIO_MACDEPLOYQT}\")
        set(QT_QML_DIR \"${QT6_INSTALL_PREFIX}/${QT6_INSTALL_QML}\")
        set(PKG_APP \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/Nitro Sound Studio.app\")
        set(PKG_DOCS_DIR \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}\")
        set(LGPL21 \"${PROJECT_SOURCE_DIR}/third_party/licenses/LGPL-2.1.txt\")
        include(\"${CMAKE_CURRENT_SOURCE_DIR}/package_mac.cmake\")")
    add_custom_target(package-gui
        # Clear only what the package owns: the prefix may be a folder with other things in it.
        # (clean_mac.cmake honours DESTDIR, as the install below does.)
        COMMAND ${CMAKE_COMMAND} "-DPKG_PREFIX=${CMAKE_INSTALL_PREFIX}" -P "${CMAKE_CURRENT_SOURCE_DIR}/clean_mac.cmake"
        COMMAND ${CMAKE_COMMAND} --install "${CMAKE_BINARY_DIR}" --config $<CONFIG>
        DEPENDS ds-studio-gui ds-studio
        COMMENT "Packaging Nitro Sound Studio into ${CMAKE_INSTALL_PREFIX}"
        VERBATIM)
endif()

# Qt's generated QML cache loader is not -Wpedantic clean; everything else keeps its warnings.
if(NOT MSVC)
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/.rcc/qmlcache/ds-studio-gui_qmlcache_loader.cpp"
        TARGET_DIRECTORY ds-studio-gui PROPERTIES COMPILE_OPTIONS "-Wno-pedantic")
endif()

if(BUILD_TESTING)
    # The controller on miniaudio's null device, against the synthetic archive from tests/gui_fixture.py.
    qt_add_executable(test_studio ${PROJECT_SOURCE_DIR}/tests/test_studio.cpp)
    target_link_libraries(test_studio PRIVATE ds_studio_controller Qt6::Test Qt6::Quick Qt6::Qml)
    # The window's QML module built into the test too, PianoRollView with it, so the test loads what the app loads.
    qt_add_qml_module(test_studio
        URI DSStudio
        VERSION 1.0
        OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/test_qml/DSStudio"
        QML_FILES Studio.qml PianoRoll.qml Waveform.qml
        SOURCES PianoRollView.h PianoRollView.cpp)
    if(DS_STUDIO_SANITIZERS)
        target_link_options(test_studio PRIVATE -fsanitize=address,undefined)
    endif()
    add_test(NAME gui_controller
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/run_with_fixture.py"
                "$<TARGET_FILE:test_studio>")
    # The window itself: the QML loads and binds to the controller with no warnings.
    add_test(NAME gui_smoke COMMAND ds-studio-gui --smoke-test)
    set_tests_properties(gui_controller gui_smoke PROPERTIES TIMEOUT 120 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    if(WIN32)
        # Unpackaged test binaries need Qt's DLLs on PATH, including when launched by Python.
        # Escape the Windows path separators so ENVIRONMENT keeps this as one assignment.
        string(REPLACE ";" "\\;" DS_STUDIO_TEST_PATH "$ENV{PATH}")
        set_property(TEST gui_controller gui_smoke APPEND PROPERTY ENVIRONMENT
            "PATH=$<TARGET_FILE_DIR:Qt6::Core>\\;${DS_STUDIO_TEST_PATH}")
    endif()
endif()
