qt_add_executable(avm main.cpp)
target_link_libraries(avm PRIVATE Qt6::Quick Qt6::QuickControls2 avmcore avmdisplay)
