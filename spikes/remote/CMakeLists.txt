cmake_minimum_required(VERSION 3.16)
project(remote-spike LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

# Sanitizers for the 0c test run: -DMITHNAH_SANITIZE=address,undefined
set(MITHNAH_SANITIZE "" CACHE STRING "comma separated -fsanitize= list")

# QtCore + QtNetwork + QtWebSockets only. No QtGui/QtWidgets/QtQml, no Qt HTTP client, no TLS.
find_package(Qt5 5.15 REQUIRED COMPONENTS Core Network WebSockets)

add_executable(remote-server server/main.cpp server/RemoteServer.cpp server/web.qrc)
target_link_libraries(remote-server PRIVATE Qt5::Core Qt5::Network Qt5::WebSockets)
target_compile_options(remote-server PRIVATE -Wall -Wextra -Werror)

if(WIN32)
  target_compile_definitions(remote-server PRIVATE _WIN32_WINNT=0x0601 WINVER=0x0601 NTDDI_VERSION=0x06010000)
endif()

if(MITHNAH_SANITIZE)
  target_compile_options(remote-server PRIVATE -fsanitize=${MITHNAH_SANITIZE} -fno-omit-frame-pointer -g -O1)
  target_link_options(remote-server PRIVATE -fsanitize=${MITHNAH_SANITIZE})
endif()
