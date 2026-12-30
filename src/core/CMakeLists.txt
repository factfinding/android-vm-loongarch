qt_add_library(avmcore STATIC
    agentclient.cpp agentclient.h
    agentframe.cpp agentframe.h
    appinfo.h
    appupdater.cpp appupdater.h
    gamepads.cpp gamepads.h
    hostcheck.cpp hostcheck.h
    imagestore.cpp imagestore.h
    paths.cpp paths.h
    qemuargs.cpp qemuargs.h
    qmpclient.cpp qmpclient.h
    vmcontroller.cpp vmcontroller.h
    vmsettings.cpp vmsettings.h
)
target_include_directories(avmcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(avmcore PUBLIC AVM_VERSION="${PROJECT_VERSION}")
target_link_libraries(avmcore PUBLIC Qt6::Core Qt6::Network)
