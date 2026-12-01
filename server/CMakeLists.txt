cmake_minimum_required(VERSION 3.21)
project(lncomm-server VERSION 0.1.0 LANGUAGES CXX)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "O servidor usa epoll/signalfd e só pode ser compilado no Linux.")
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Tipo de build" FORCE)
endif()

include(GNUInstallDirs)

if(NOT TARGET lncomm_common)
    include(CTest)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../common ${CMAKE_CURRENT_BINARY_DIR}/common)
endif()

# Leitura da configuração, usada pelo servidor e pela lncomm-users.
add_library(lncomm_server_config STATIC
    src/config.cpp
    src/config.h
    src/ini.cpp
    src/ini.h
    src/log.cpp
    src/log.h
)
target_link_libraries(lncomm_server_config PUBLIC lncomm_common)
target_compile_options(lncomm_server_config PRIVATE -Wall -Wextra)

add_executable(lncomm-server
    src/main.cpp
    src/server.cpp
    src/server.h
    src/udp_socket.cpp
    src/udp_socket.h
)
target_link_libraries(lncomm-server PRIVATE lncomm_server_config)
target_compile_options(lncomm-server PRIVATE -Wall -Wextra)

add_executable(lncomm-users
    src/users_main.cpp
    src/usersfile.cpp
    src/usersfile.h
)
target_link_libraries(lncomm-users PRIVATE lncomm_server_config)
target_compile_options(lncomm-users PRIVATE -Wall -Wextra)

# ---------------------------------------------------------------------------
# Instalação
#
# O destino (servidor de produção ou esta máquina) é definido em deploy.cmake.
#
# Os diretórios abaixo são absolutos e não dependem do prefixo: o sistema e o
# executável sempre procuram os arquivos neles. DESTDIR é respeitado.

set(LNCOMM_DEPLOY_CONFIG ${CMAKE_CURRENT_SOURCE_DIR}/deploy.cmake CACHE FILEPATH
    "Arquivo com o destino da instalação")
set(LNCOMM_CONFIG_DIR /etc/lncomm CACHE PATH
    "Diretório de configuração (também é o padrão usado pelo executável)")
set(LNCOMM_SYSTEMD_UNIT_DIR "" CACHE STRING
    "Diretório de serviços do systemd (vazio = detecta no sistema de destino)")
set(LNCOMM_SYSUSERS_DIR /usr/lib/sysusers.d CACHE PATH "Diretório do systemd-sysusers")

foreach(_dir LNCOMM_DEPLOY_CONFIG LNCOMM_CONFIG_DIR LNCOMM_SYSTEMD_UNIT_DIR LNCOMM_SYSUSERS_DIR)
    if(NOT "${${_dir}}" STREQUAL "" AND NOT IS_ABSOLUTE "${${_dir}}")
        message(FATAL_ERROR "${_dir} precisa ser um caminho absoluto.")
    endif()
endforeach()

foreach(_target lncomm-server lncomm-users)
    target_compile_definitions(${_target} PRIVATE LNCOMM_CONFIG_DIR="${LNCOMM_CONFIG_DIR}")
endforeach()

# Não usa install(TARGETS), que sempre copiaria os executáveis para esta
# máquina, mesmo quando o destino é o servidor de produção.
install(CODE "
    set(LNCOMM_SOURCE_DIR \"${CMAKE_CURRENT_SOURCE_DIR}\")
    set(LNCOMM_BINARY_DIR \"${CMAKE_CURRENT_BINARY_DIR}\")
    set(LNCOMM_SERVER_BINARY \"$<TARGET_FILE:lncomm-server>\")
    set(LNCOMM_USERS_BINARY \"$<TARGET_FILE:lncomm-users>\")
    set(LNCOMM_DEPLOY_CONFIG \"${LNCOMM_DEPLOY_CONFIG}\")
    set(LNCOMM_INSTALL_BINDIR \"${CMAKE_INSTALL_BINDIR}\")
    set(LNCOMM_CONFIG_DIR \"${LNCOMM_CONFIG_DIR}\")
    set(LNCOMM_SYSTEMD_UNIT_DIR \"${LNCOMM_SYSTEMD_UNIT_DIR}\")
    set(LNCOMM_SYSUSERS_DIR \"${LNCOMM_SYSUSERS_DIR}\")
")
install(SCRIPT cmake/InstallServer.cmake)
