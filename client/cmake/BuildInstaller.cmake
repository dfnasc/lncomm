# Gera o instalador do Windows. É executado pelo target "installer", definido em
# client/CMakeLists.txt, que informa:
#   SOURCE_DIR, BINARY_DIR, CONFIG, VERSION, OBJDUMP e ISCC (opcional)

# Com "cmake -P", as políticas do projeto não se aplicam. Sem esta linha, o
# operador IN_LIST não funciona.
cmake_minimum_required(VERSION 3.21)

# ---------------------------------------------------------------------------
# Compilador do Inno Setup. É procurado a cada execução, para que não seja
# preciso configurar o projeto de novo depois de instalá-lo.

if(NOT ISCC)
    set(_x86 "ProgramFiles(x86)") # os parênteses não são aceitos em $ENV{...}
    set(_dirs "")
    foreach(_version 7 6)
        list(APPEND _dirs
            "$ENV{ProgramFiles}/Inno Setup ${_version}"
            "$ENV{${_x86}}/Inno Setup ${_version}"
            "$ENV{LOCALAPPDATA}/Programs/Inno Setup ${_version}")
    endforeach()
    find_program(ISCC NAMES ISCC PATHS ${_dirs} NO_CACHE)
endif()
if(NOT ISCC OR NOT EXISTS "${ISCC}")
    message(FATAL_ERROR
        "Inno Setup não encontrado (ISCC.exe). Instale a versão 6.3 ou mais recente:\n"
        "  https://jrsoftware.org/isdl.php\n"
        "Se ele estiver em outra pasta, configure o projeto com "
        "-DLNCOMM_ISCC=C:/caminho/ISCC.exe")
endif()

# ---------------------------------------------------------------------------
# Pacote: sempre montado do zero, para não incluir sobras de outras versões.

set(_output "${BINARY_DIR}/installer")
set(_package "${_output}/package")
file(REMOVE_RECURSE "${_package}")
execute_process(
    COMMAND "${CMAKE_COMMAND}" --install "${BINARY_DIR}" --config "${CONFIG}"
            --prefix "${_package}"
    RESULT_VARIABLE _result)
if(NOT _result EQUAL 0)
    message(FATAL_ERROR "Não foi possível montar o pacote do cliente.")
endif()

# O plugin de plataforma é carregado em tempo de execução e, por isso, não
# aparece nas importações verificadas abaixo.
foreach(_file bin/lncomm-client.exe bin/qt.conf plugins/platforms/qwindows.dll)
    if(NOT EXISTS "${_package}/${_file}")
        message(FATAL_ERROR "Arquivo obrigatório ausente no pacote: ${_file}")
    endif()
endforeach()

# ---------------------------------------------------------------------------
# Bibliotecas: cada DLL importada precisa estar no pacote ou nesta lista, que
# só contém componentes presentes em todas as edições do Windows 10 e 11.
# Existir no System32 deste computador não basta: outros programas instalam
# DLLs lá (como vcruntime140.dll). Não inclua as do Media Foundation (mf*.dll),
# ausentes nas edições N.

set(_windows_dlls
    advapi32 authz avrt bcrypt comdlg32 crypt32 d3d9 d3d11 dnsapi dwmapi dwrite
    dxgi gdi32 imagehlp imm32 iphlpapi kernel32 mpr msvcrt ncrypt netapi32
    ntdll ole32 oleaut32 propsys rpcrt4 secur32 setupapi shcore shell32 shlwapi
    user32 userenv uxtheme version winhttp winmm ws2_32 wtsapi32)

# As DLLs são procuradas na pasta do executável, inclusive as dos plugins.
file(GLOB _bundled RELATIVE "${_package}/bin" "${_package}/bin/*.dll")
list(TRANSFORM _bundled TOLOWER)

file(GLOB_RECURSE _binaries "${_package}/*.exe" "${_package}/*.dll")
set(_missing "")
foreach(_binary IN LISTS _binaries)
    execute_process(COMMAND "${OBJDUMP}" -p "${_binary}"
                    OUTPUT_VARIABLE _headers RESULT_VARIABLE _result ERROR_QUIET)
    string(REGEX MATCHALL "DLL Name: [^\r\n]+" _imports "${_headers}")
    # Todo binário do Windows importa alguma DLL; uma lista vazia indicaria que
    # a verificação não funcionou.
    if(NOT _result EQUAL 0 OR NOT _imports)
        message(FATAL_ERROR "Não foi possível ler as dependências de ${_binary}")
    endif()
    foreach(_import IN LISTS _imports)
        string(REPLACE "DLL Name: " "" _dll "${_import}")
        string(STRIP "${_dll}" _dll)
        string(TOLOWER "${_dll}" _dll)
        string(REGEX REPLACE "\\.dll$" "" _name "${_dll}")
        if(NOT _dll IN_LIST _bundled AND NOT _name IN_LIST _windows_dlls
           AND NOT _name MATCHES "^(api|ext)-ms-win-")
            file(RELATIVE_PATH _relative "${_package}" "${_binary}")
            list(APPEND _missing "${_dll} (usada por ${_relative})")
        endif()
    endforeach()
endforeach()
if(_missing)
    list(JOIN _missing "\n  " _missing)
    message(FATAL_ERROR
        "O instalador não foi gerado, pois dependeria de bibliotecas fora do pacote:\n"
        "  ${_missing}\n"
        "Inclua-as no pacote. Só as acrescente à lista de BuildInstaller.cmake se fizerem parte "
        "de todas as edições do Windows.")
endif()
list(LENGTH _binaries _count)
message(STATUS "Bibliotecas conferidas em ${_count} binários: o pacote está completo")

# ---------------------------------------------------------------------------
# Instalador

set(_setup "${_output}/lncomm-client-${VERSION}-setup.exe")
file(REMOVE "${_setup}")
file(TO_NATIVE_PATH "${_package}" _package_native)
file(TO_NATIVE_PATH "${_output}" _output_native)
file(TO_NATIVE_PATH "${SOURCE_DIR}/installer/lncomm-client.iss" _script)
execute_process(
    COMMAND "${ISCC}" /Qp "/DAppVersion=${VERSION}" "/DPackageDir=${_package_native}"
            "/DOutputDir=${_output_native}" "${_script}"
    RESULT_VARIABLE _result)
if(NOT _result EQUAL 0 OR NOT EXISTS "${_setup}")
    message(FATAL_ERROR "O Inno Setup não gerou o instalador. Veja o erro acima.")
endif()
message(STATUS "Instalador gerado: ${_setup}")
