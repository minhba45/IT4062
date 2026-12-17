# Client giao dien Qt. Build qua Makefile goc: make gui
cmake_minimum_required(VERSION 3.16)
project(client_gui LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)

qt_add_executable(client_gui
    main.cpp
    mainwindow.cpp
    connection.cpp
    # Thu vien C dung chung voi server va client CLI
    ${ROOT}/src/common/protocol.c
    ${ROOT}/src/common/log.c
    ${ROOT}/src/client/commands.c
)
qt_add_resources(client_gui "style" PREFIX "/" FILES style.qss)

target_include_directories(client_gui PRIVATE ${ROOT}/include)
target_compile_definitions(client_gui PRIVATE _GNU_SOURCE)
target_compile_options(client_gui PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(client_gui PRIVATE Qt6::Widgets)

set_target_properties(client_gui PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${ROOT}/bin)
