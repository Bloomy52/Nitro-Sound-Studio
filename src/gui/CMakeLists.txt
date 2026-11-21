# The Qt Quick window (option DS_STUDIO_GUI). It plays in-process through ds_studio_playback: no helper binaries.
qt_standard_project_setup(REQUIRES 6.5)

qt_add_library(ds_studio_gui STATIC StudioController.cpp StudioController.h SongNames.cpp SongNames.h)
target_include_directories(ds_studio_gui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# Qt's `slots` and `signals` macros would collide with ordinary C++ names in the core headers.
target_compile_definitions(ds_studio_gui PUBLIC QT_NO_KEYWORDS)
target_link_libraries(ds_studio_gui PUBLIC ds_studio_playback ds_studio_export Qt6::Core Qt6::Widgets)
ds_studio_configure(ds_studio_gui)

# Song names (docs/SONG_NAMES.md): every song-names/*.json of the source tree is compiled in as :/song-names.
# Adding or removing a file there re-runs CMake by itself; with none, the app simply has no built-in names.
file(GLOB DS_STUDIO_SONG_NAMES CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/song-names/*.json")
if(DS_STUDIO_SONG_NAMES)
    qt_add_resources(ds_studio_gui song_names PREFIX "/song-names" BASE "${PROJECT_SOURCE_DIR}/song-names"
                     FILES ${DS_STUDIO_SONG_NAMES})
endif()

qt_add_executable(ds-studio-gui WIN32 MACOSX_BUNDLE main.cpp)
set_target_properties(ds-studio-gui PROPERTIES
    OUTPUT_NAME "DS Studio"
    MACOSX_BUNDLE_BUNDLE_NAME "DS Studio"
    MACOSX_BUNDLE_GUI_IDENTIFIER "local.dsstudio.studio")
qt_add_resources(ds-studio-gui app_icon PREFIX "/icons" BASE "${PROJECT_SOURCE_DIR}"
                 FILES "${PROJECT_SOURCE_DIR}/DS studio icon.png")
if(APPLE)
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
target_link_libraries(ds-studio-gui PRIVATE ds_studio_gui Qt6::Gui Qt6::Qml Qt6::Quick)
if(DS_STUDIO_SANITIZERS)
    target_link_options(ds-studio-gui PRIVATE -fsanitize=address,undefined)
endif()
# Qt's generated QML cache loader is not -Wpedantic clean; everything else keeps its warnings.
if(NOT MSVC)
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/.rcc/qmlcache/ds-studio-gui_qmlcache_loader.cpp"
        TARGET_DIRECTORY ds-studio-gui PROPERTIES COMPILE_OPTIONS "-Wno-pedantic")
endif()

if(BUILD_TESTING)
    # The controller on miniaudio's null device, against the synthetic archive from tests/gui_fixture.py.
    qt_add_executable(test_studio ${PROJECT_SOURCE_DIR}/tests/test_studio.cpp)
    target_link_libraries(test_studio PRIVATE ds_studio_gui Qt6::Test Qt6::Quick Qt6::Qml)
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
endif()
