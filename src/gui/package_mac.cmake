# Run at install time on macOS. Input: PKG_APP (the installed DS Studio.app), MACDEPLOYQT, QML_SCAN_DIR.
# Studio.qml only imports QtQuick, QtQuick.Controls.Basic and QtQuick.Layouts. Let macdeployqt copy Qt's frameworks,
# plugins and QML modules for just those imports, and point every binary at them.
file(WRITE "${QML_SCAN_DIR}/imports.qml" "import QtQuick\nimport QtQuick.Controls.Basic\nimport QtQuick.Layouts\nItem {}\n")
execute_process(COMMAND "${MACDEPLOYQT}" "${PKG_APP}" "-qmldir=${QML_SCAN_DIR}" -appstore-compliant -always-overwrite
    RESULT_VARIABLE result)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "macdeployqt failed on ${PKG_APP} (${result})")
endif()

# macdeployqt follows Qt's `depends` lines and ships every Controls style, the QML dialogs, shapes, particles and so
# on. Drop what the window never loads (the audit below fails the install if that went too far).
set(qml "${PKG_APP}/Contents/Resources/qml")
foreach(s Fusion Imagine Material Universal FluentWinUI3 Native iOS macOS designer)
    file(REMOVE_RECURSE "${qml}/QtQuick/Controls/${s}")
endforeach()
foreach(m QtQuick/Dialogs QtQuick/Effects QtQuick/Shapes QtQuick/NativeStyle QtQuick/Particles QtQuick/Timeline
          QtQuick/VectorImage QtQuick/tooling QtQuick/LocalStorage QtQml/XmlListModel QtQml/DesignSupport Qt/labs)
    file(REMOVE_RECURSE "${qml}/${m}")
endforeach()
# The window does no networking and its one image is a PNG that QtGui reads itself.
file(REMOVE_RECURSE "${PKG_APP}/Contents/PlugIns/tls" "${PKG_APP}/Contents/PlugIns/networkinformation"
     "${PKG_APP}/Contents/PlugIns/imageformats" "${PKG_APP}/Contents/PlugIns/iconengines"
     "${PKG_APP}/Contents/PlugIns/sqldrivers")
set(re "(quickcontrols2(fusion|imagine|material|universal|fluentwinui3|ios|macos|native)|quickdialogs|quickeffects|effectsplugin|qmlshapes|quickshapes|nativestyle|quickparticles|particlesplugin|quickvectorimage|vectorimagehelpers|labsstylekit|folderlistmodel|quicktooling|qmlxmllistmodel|qmllocalstorage|qmldesignsupport|quicktimeline|qt6sql|qtsql|qtsvg)")
file(GLOB_RECURSE bins LIST_DIRECTORIES false "${PKG_APP}/Contents/Frameworks/*" "${PKG_APP}/Contents/PlugIns/*")
foreach(b ${bins})
    get_filename_component(n "${b}" NAME)
    string(TOLOWER "${n}" lower)
    if(lower MATCHES "${re}")
        file(REMOVE "${b}")
    endif()
endforeach()
# What is left of those frameworks is empty folders and dangling symlinks.
file(GLOB fw LIST_DIRECTORIES true "${PKG_APP}/Contents/Frameworks/*.framework")
foreach(f ${fw})
    get_filename_component(n "${f}" NAME_WE)
    string(TOLOWER "${n}" lower)
    if(lower MATCHES "${re}")
        file(REMOVE_RECURSE "${f}")
    endif()
endforeach()

# The bundle must not point at Qt (or anything else) outside itself: audit it, then re-sign it ad hoc, since
# rewriting the load paths invalidated the signatures and Apple silicon refuses to run unsigned code.
file(GLOB_RECURSE bins LIST_DIRECTORIES false "${PKG_APP}/Contents/*")
foreach(b ${bins})
    execute_process(COMMAND file -b "${b}" OUTPUT_VARIABLE kind OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT kind MATCHES "Mach-O")
        continue()
    endif()
    execute_process(COMMAND otool -L "${b}" OUTPUT_VARIABLE out RESULT_VARIABLE result)
    if(NOT result STREQUAL "0")
        message(FATAL_ERROR "otool could not inspect ${b} (${result})")
    endif()
    # A library's own install name is its first line; macdeployqt leaves Homebrew's there, and nothing loads by it.
    execute_process(COMMAND otool -D "${b}" OUTPUT_VARIABLE id_out)
    string(REPLACE "\n" ";" id_lines "${id_out}")
    set(own_id "")
    list(LENGTH id_lines id_count)
    if(id_count GREATER 1)
        list(GET id_lines 1 own_id)
    endif()
    string(REGEX MATCHALL "\n\t[^ ]+" deps "${out}")
    foreach(d ${deps})
        string(STRIP "${d}" d)
        if(d STREQUAL own_id)
            continue()
        endif()
        if(d MATCHES "^(@rpath/|@executable_path/../Frameworks/)")
            string(REGEX REPLACE "^(@rpath/|@executable_path/../Frameworks/)" "" rel "${d}")
            if(NOT EXISTS "${PKG_APP}/Contents/Frameworks/${rel}")
                message(FATAL_ERROR "${b} needs ${d}, which is not in the bundle")
            endif()
        endif()
        if(NOT d MATCHES "^(@rpath/|@executable_path/|@loader_path/|/usr/lib/|/System/Library/)")
            message(FATAL_ERROR "${b} links ${d}, which is outside the bundle")
        endif()
    endforeach()
endforeach()
message(STATUS "Package audit: DS Studio.app links only itself and the system")

execute_process(COMMAND codesign --force --deep --sign - "${PKG_APP}" RESULT_VARIABLE result)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "codesign failed on ${PKG_APP} (${result})")
endif()
