# Projeto agregador. "server/" e "client/" também podem ser configurados
# isoladamente (cmake -S server ... / cmake -S client ...).
cmake_minimum_required(VERSION 3.21)
project(lncomm VERSION 0.1.0 LANGUAGES CXX)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(_server_default ON)
else()
    set(_server_default OFF)
endif()

option(LNCOMM_BUILD_SERVER "Compila o servidor (somente Linux)" ${_server_default})
option(LNCOMM_BUILD_CLIENT "Compila o cliente Qt" ON)

include(CTest)

add_subdirectory(common)
if(LNCOMM_BUILD_SERVER)
    add_subdirectory(server)
endif()
if(LNCOMM_BUILD_CLIENT)
    add_subdirectory(client)
endif()
