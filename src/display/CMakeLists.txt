qt_add_library(avmdisplay STATIC
    displayclient.cpp displayclient.h
    frame.cpp frame.h
    keymap.cpp keymap.h
    touchinput.cpp touchinput.h
    vmview.cpp vmview.h
)
target_include_directories(avmdisplay PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(avmdisplay PUBLIC Qt6::Core Qt6::Gui Qt6::Quick PRIVATE PkgConfig::GIO PkgConfig::EGL)
