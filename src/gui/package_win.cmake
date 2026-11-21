# Run at install time on Windows, after Qt's deploy script: drop what the window never loads, then check
# that what is left is complete. Input: PKG_ROOT (the runtime/ folder).
# Studio.qml only imports QtQuick, QtQuick.Controls.Basic and QtQuick.Layouts, but the deploy script follows
# Qt's `depends` lines and ships every Controls style, the QML dialogs, shapes, particles and so on.
set(qml "${PKG_ROOT}/qml")
foreach(s Fusion Imagine Material Universal FluentWinUI3 Windows)
    file(REMOVE_RECURSE "${qml}/QtQuick/Controls/${s}")
endforeach()
foreach(m QtQuick/Dialogs QtQuick/Effects QtQuick/Shapes QtQuick/NativeStyle QtQuick/Particles QtQuick/VectorImage
          QtQuick/tooling QtQuick/LocalStorage QtQml/XmlListModel QtQml/DesignSupport Qt/labs)
    file(REMOVE_RECURSE "${qml}/${m}")
endforeach()
# The window does no networking, its one image is a PNG that QtGui reads itself, and it runs on Direct3D 11
# (dxcompiler and dxil are for Direct3D 12) with no QML debugger.
file(REMOVE_RECURSE "${PKG_ROOT}/plugins/tls" "${PKG_ROOT}/plugins/networkinformation"
     "${PKG_ROOT}/plugins/imageformats" "${PKG_ROOT}/plugins/qmltooling" "${PKG_ROOT}/plugins/iconengines" "${PKG_ROOT}/plugins/sqldrivers")

# Matching libraries and plugins, case-insensitively.
set(re "(quickcontrols2(fusion|imagine|material|universal|fluentwinui3|windows)|quickdialogs|quickeffects|effectsplugin|qmlshapes|quickshapes|quicknativestyle|quickparticles|quickvectorimage|labsstylekit|folderlistmodel|quicktooling|qmlxmllistmodel|qmllocalstorage|qmldesignsupport|qt6sql|qt6svg|dxcompiler|dxil)")
set(removed 0)
file(GLOB_RECURSE bins LIST_DIRECTORIES false "${PKG_ROOT}/*.dll")
foreach(b ${bins})
    get_filename_component(n "${b}" NAME)
    string(TOLOWER "${n}" lower)
    if(lower MATCHES "${re}")
        file(REMOVE "${b}")
        math(EXPR removed "${removed} + 1")
    endif()
endforeach()
# Every qmldir says `prefer :/qt-project.org/...`: the QML is compiled into the plugins, so the .qml, .qmltypes
# and images beside the qmldir files are only for tools. Keep the qmldirs and the plugins.
file(GLOB_RECURSE x LIST_DIRECTORIES false "${qml}/*")
list(FILTER x EXCLUDE REGEX "/qmldir$|\.dll$")
file(REMOVE ${x})
message(STATUS "Package prune: removed ${removed} unused Qt libraries and plugins")

# Everything left must have the libraries it links against: a prune that went too far fails the install.
find_program(DUMPBIN dumpbin HINTS "$ENV{VCToolsInstallDir}/bin/Hostx64/x64")
if(NOT DUMPBIN)
    get_filename_component(_cl "${CMAKE_CXX_COMPILER}" DIRECTORY)
    find_program(DUMPBIN dumpbin HINTS "${_cl}")
endif()
if(DUMPBIN)
    file(GLOB_RECURSE bins LIST_DIRECTORIES false "${PKG_ROOT}/*.dll" "${PKG_ROOT}/*.exe")
    foreach(b ${bins})
        execute_process(COMMAND "${DUMPBIN}" /nologo /dependents "${b}"
            OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE result)
        if(NOT result STREQUAL "0")
            message(FATAL_ERROR "dumpbin could not inspect ${b} (${result}): ${err}")
        endif()
        string(REGEX MATCHALL "[^ \t\r\n]+\.[dD][lL][lL]" deps "${out}")
        foreach(d ${deps})
            string(TOLOWER "${d}" ld)
            if(ld MATCHES "^qt6" AND NOT EXISTS "${PKG_ROOT}/${d}")
                message(FATAL_ERROR "${b} needs ${d}, which is no longer bundled")
            endif()
        endforeach()
    endforeach()
    message(STATUS "Package audit: every Qt library is present")
else()
    message(STATUS "Package audit: dumpbin not found, skipping the dependency check")
endif()
