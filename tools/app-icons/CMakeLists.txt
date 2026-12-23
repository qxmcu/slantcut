qt_add_executable(make-app-icons main.cpp)
target_link_libraries(make-app-icons PRIVATE Qt6::Gui Qt6::Svg slantcut_options)
