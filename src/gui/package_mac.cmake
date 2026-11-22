# Run at install time on macOS. Input: PKG_APP (the installed DS Studio.app), MACDEPLOYQT, QML_SCAN_DIR.
# Studio.qml only imports QtQuick, QtQuick.Controls.Basic and QtQuick.Layouts. Let macdeployqt copy Qt's frameworks,
# plugins and QML modules for just those imports, and point every binary at them.
file(WRITE "${QML_SCAN_DIR}/imports.qml" "import QtQuick\nimport QtQuick.Controls.Basic\nimport QtQuick.Layouts\nItem {}\n")
execute_process(COMMAND "${MACDEPLOYQT}" "${PKG_APP}" "-qmldir=${QML_SCAN_DIR}" -appstore-compliant -always-overwrite
    RESULT_VARIABLE result)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "macdeployqt failed on ${PKG_APP} (${result})")
endif()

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
