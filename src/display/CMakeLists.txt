# Holding the mouse pointer on Wayland, from wayland-protocols
pkg_check_modules(WAYLAND REQUIRED IMPORTED_TARGET wayland-client)
find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
set(protocols)
foreach(p pointer-constraints-unstable-v1 relative-pointer-unstable-v1)
    set(xml ${CMAKE_CURRENT_SOURCE_DIR}/protocols/${p}.xml)
    add_custom_command(
        OUTPUT ${p}-client-protocol.h ${p}-protocol.c
        COMMAND ${WAYLAND_SCANNER} client-header ${xml} ${p}-client-protocol.h
        COMMAND ${WAYLAND_SCANNER} private-code ${xml} ${p}-protocol.c
        DEPENDS ${xml})
    list(APPEND protocols ${CMAKE_CURRENT_BINARY_DIR}/${p}-client-protocol.h ${CMAKE_CURRENT_BINARY_DIR}/${p}-protocol.c)
endforeach()
set_source_files_properties(${protocols} PROPERTIES SKIP_AUTOGEN ON)

qt_add_library(avmdisplay STATIC
    displayclient.cpp displayclient.h
    frame.cpp frame.h
    keymap.cpp keymap.h
    keymapper.cpp keymapper.h
    keymapping.cpp keymapping.h
    pointerlock.cpp pointerlock.h
    touchinput.cpp touchinput.h
    vmview.cpp vmview.h
    ${protocols}
)
target_include_directories(avmdisplay PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(avmdisplay PUBLIC Qt6::Core Qt6::Gui Qt6::Quick
    PRIVATE Qt6::GuiPrivate PkgConfig::GIO PkgConfig::EGL PkgConfig::WAYLAND)
