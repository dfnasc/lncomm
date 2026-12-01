# Executado por "cmake --install" (ou pelo target install). As variáveis
# LNCOMM_* são definidas em server/CMakeLists.txt.
#
# Monta um pacote na pasta de build e o instala:
#   - em DESTDIR, se estiver definido (criação de pacotes);
#   - por ssh/scp, se LNCOMM_DEPLOY_HOST estiver preenchido;
#   - nesta máquina, nos demais casos.

# Lido aqui, e não na configuração do projeto, para que uma mudança de
# endereço valha imediatamente.
if(NOT EXISTS "${LNCOMM_DEPLOY_CONFIG}")
    message(FATAL_ERROR "Arquivo de configuração não encontrado: ${LNCOMM_DEPLOY_CONFIG}")
endif()
foreach(_name HOST USER PORT IDENTITY RESTART)
    set(LNCOMM_DEPLOY_${_name} "")
endforeach()
include("${LNCOMM_DEPLOY_CONFIG}")
string(STRIP "${LNCOMM_DEPLOY_HOST}" LNCOMM_DEPLOY_HOST)

set(_remote FALSE)
if("$ENV{DESTDIR}" STREQUAL "" AND NOT LNCOMM_DEPLOY_HOST STREQUAL "")
    set(_remote TRUE)
    if(NOT "$ENV{SUDO_USER}" STREQUAL "")
        message(FATAL_ERROR
            "Execute a instalação remota sem sudo: com ele, seriam usadas as chaves SSH do root "
            "desta máquina. O sudo é usado automaticamente no servidor.")
    endif()
endif()

# ---------------------------------------------------------------------------
# Pacote. O serviço é gerado aqui para usar o prefixo real, inclusive com
# "--prefix". Na instalação remota, o prefixo se refere ao servidor.

get_filename_component(_prefix "${CMAKE_INSTALL_PREFIX}" ABSOLUTE)
get_filename_component(LNCOMM_BINDIR "${LNCOMM_INSTALL_BINDIR}" ABSOLUTE BASE_DIR "${_prefix}")

# Os caminhos são inseridos no script de instalação e no serviço.
foreach(_dir LNCOMM_BINDIR LNCOMM_CONFIG_DIR LNCOMM_SYSTEMD_UNIT_DIR LNCOMM_SYSUSERS_DIR)
    if("${${_dir}}" MATCHES "[^A-Za-z0-9._/+-]")
        message(FATAL_ERROR "Caminho com caracteres não permitidos: ${${_dir}}")
    endif()
endforeach()

set(_package "${LNCOMM_BINARY_DIR}/package")
file(REMOVE_RECURSE "${_package}")
file(COPY "${LNCOMM_SERVER_BINARY}" "${LNCOMM_USERS_BINARY}" DESTINATION "${_package}/bin")
file(COPY "${LNCOMM_SOURCE_DIR}/config/server.conf"
          "${LNCOMM_SOURCE_DIR}/config/channels.conf"
          "${LNCOMM_SOURCE_DIR}/config/users.conf"
     DESTINATION "${_package}/config")
configure_file("${LNCOMM_SOURCE_DIR}/systemd/lncomm-server.service.in"
               "${_package}/lncomm-server.service" @ONLY NEWLINE_STYLE UNIX)
configure_file("${LNCOMM_SOURCE_DIR}/systemd/lncomm.sysusers.in"
               "${_package}/lncomm.conf" @ONLY NEWLINE_STYLE UNIX)
configure_file("${LNCOMM_SOURCE_DIR}/cmake/install.sh.in"
               "${_package}/install.sh" @ONLY NEWLINE_STYLE UNIX)

# ---------------------------------------------------------------------------
# Instalação

set(_restart 0)
set(_options "")
if(LNCOMM_DEPLOY_RESTART)
    set(_restart 1)
    set(_options --restart)
endif()

if(_remote)
    message(STATUS "Instalação remota em ${LNCOMM_DEPLOY_HOST} (${LNCOMM_DEPLOY_CONFIG})")
    execute_process(
        COMMAND bash "${LNCOMM_SOURCE_DIR}/cmake/deploy.sh" "${_package}" "${LNCOMM_DEPLOY_HOST}"
                "${LNCOMM_DEPLOY_USER}" "${LNCOMM_DEPLOY_PORT}" "${LNCOMM_DEPLOY_IDENTITY}"
                "${_restart}"
        RESULT_VARIABLE _result)
else()
    if("$ENV{DESTDIR}" STREQUAL "")
        message(STATUS "Instalação nesta máquina (LNCOMM_DEPLOY_HOST está vazio)")
    else()
        message(STATUS "Cópia para $ENV{DESTDIR} (DESTDIR)")
    endif()
    execute_process(COMMAND sh "${_package}/install.sh" ${_options} RESULT_VARIABLE _result)
endif()
if(NOT _result EQUAL 0)
    message(FATAL_ERROR "A instalação não foi concluída. Veja o erro acima.")
endif()
