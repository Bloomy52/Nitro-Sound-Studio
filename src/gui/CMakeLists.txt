# The Qt Quick window (option DS_STUDIO_GUI). It plays in-process through ds_studio_playback: no helper binaries.
qt_standard_project_setup(REQUIRES 6.5)

qt_add_library(ds_studio_gui STATIC StudioController.cpp StudioController.h)
target_include_directories(ds_studio_gui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# Qt's `slots` and `signals` macros would collide with ordinary C++ names in the core headers.
target_compile_definitions(ds_studio_gui PUBLIC QT_NO_KEYWORDS)
target_link_libraries(ds_studio_gui PUBLIC ds_studio_playback ds_studio_export Qt6::Core Qt6::Widgets)
ds_studio_configure(ds_studio_gui)

qt_add_executable(ds-studio-gui WIN32 MACOSX_BUNDLE main.cpp)
set_target_properties(ds-studio-gui PROPERTIES
    OUTPUT_NAME "DS Studio"
    MACOSX_BUNDLE_BUNDLE_NAME "DS Studio"
    MACOSX_BUNDLE_GUI_IDENTIFIER "local.dsstudio.studio")
qt_add_qml_module(ds-studio-gui
    URI DSStudio
    VERSION 1.0
    QML_FILES Studio.qml PianoRoll.qml Waveform.qml)
target_link_libraries(ds-studio-gui PRIVATE ds_studio_gui Qt6::Gui Qt6::Qml Qt6::Quick)
if(DS_STUDIO_SANITIZERS)
    target_link_options(ds-studio-gui PRIVATE -fsanitize=address,undefined)
endif()
# Qt's generated QML cache loader is not -Wpedantic clean; everything else keeps its warnings.
if(NOT MSVC)
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/.rcc/qmlcache/ds-studio-gui_qmlcache_loader.cpp"
        TARGET_DIRECTORY ds-studio-gui PROPERTIES COMPILE_OPTIONS "-Wno-pedantic")
endif()
