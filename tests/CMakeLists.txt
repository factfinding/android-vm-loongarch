function(avm_test name)
    qt_add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE Qt6::Test avmcore avmdisplay)
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endfunction()

avm_test(core_test)
avm_test(image_test)
avm_test(touch_test)
avm_test(keymapper_test)
# Needs QEMU with the D-Bus display and the test guest: scripts/dev.sh test makes both available.
avm_test(vm_test)
set_tests_properties(vm_test PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP   : .*no test guest")
avm_test(ui_test)
target_link_libraries(ui_test PRIVATE avmui avmuiplugin)
set_tests_properties(ui_test PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP   : .*no test guest")

# The program with a real Android, driven by hand, see the beginning of the file
qt_add_executable(android_drive android_drive.cpp)
target_link_libraries(android_drive PRIVATE Qt6::Test avmcore avmdisplay avmui avmuiplugin)
