# The user interface is a library, so that a test can use it.
qt_add_library(avmui STATIC)
file(GLOB qml RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS qml/*.qml)
foreach(file ${qml})
    # In the root of the module, where files see each other and the types from C++
    get_filename_component(name ${file} NAME)
    set_source_files_properties(${file} PROPERTIES QT_RESOURCE_ALIAS ${name})
endforeach()
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
file(GLOB icons RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS icons/*.svg)
qt_add_qml_module(avmui
    URI AndroidVm
    VERSION 1.0
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/AndroidVm
    QML_FILES ${qml}
    SOURCES
        appsmodel.cpp appsmodel.h
        backend.cpp backend.h
        translation.cpp translation.h
        iconprovider.cpp iconprovider.h
        singleinstance.cpp singleinstance.h
        ui.cpp ui.h
    RESOURCES ${icons}
)
target_include_directories(avmui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(avmui PUBLIC Qt6::Quick Qt6::QuickControls2 Qt6::Svg avmcore avmdisplay PRIVATE avmuiplugin)

qt_add_executable(avm main.cpp)
target_link_libraries(avm PRIVATE avmui avmuiplugin)
