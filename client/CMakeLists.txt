cmake_minimum_required(VERSION 3.21)
project(lncomm-client VERSION 0.2.0 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Tipo de build" FORCE)
endif()

include(GNUInstallDirs)

# Multimedia fornece o acesso ao microfone e aos alto-falantes.
find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets Network Multimedia)
qt_standard_project_setup()

if(NOT TARGET lncomm_common)
    include(CTest)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../common ${CMAKE_CURRENT_BINARY_DIR}/common)
endif()

qt_add_executable(lncomm-client
    src/audioengine.cpp
    src/audioengine.h
    src/channelpicker.cpp
    src/channelpicker.h
    src/engine.cpp
    src/engine.h
    src/globalhotkeys.cpp
    src/globalhotkeys.h
    src/hotkeyedit.cpp
    src/hotkeyedit.h
    src/jittermixer.cpp
    src/jittermixer.h
    src/keyboardstate.h
    src/main.cpp
    src/mainwindow.cpp
    src/mainwindow.h
    src/outputvolumemonitor.h
    src/overlaywindow.cpp
    src/overlaywindow.h
    src/radioclient.cpp
    src/radioclient.h
    src/resampler.cpp
    src/resampler.h
    src/settings.cpp
    src/settings.h
    src/settingsdialog.cpp
    src/settingsdialog.h
    src/sounds.cpp
    src/sounds.h
    src/transmissionbanner.cpp
    src/transmissionbanner.h
    src/voiceresampler.cpp
    src/voiceresampler.h
)

target_compile_definitions(lncomm-client PRIVATE
    QT_NO_CAST_FROM_ASCII
    LNCOMM_VERSION="${PROJECT_VERSION}"
)

# Leitura global do teclado e aviso de mudança no volume do sistema, específicos
# de cada plataforma.
if(WIN32)
    target_sources(lncomm-client PRIVATE
        resources/lncomm-client.rc
        src/keyboardstate_win.cpp
        src/outputvolumemonitor_win.cpp
    )
    # Permite que o compilador de recursos encontre o ícone.
    target_include_directories(lncomm-client PRIVATE resources)
    target_compile_definitions(lncomm-client PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(lncomm-client PRIVATE ole32 user32)
    set_target_properties(lncomm-client PROPERTIES WIN32_EXECUTABLE ON)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(X11 REQUIRED)
    target_sources(lncomm-client PRIVATE
        src/keyboardstate_x11.cpp
        src/outputvolumemonitor_stub.cpp
    )
    target_link_libraries(lncomm-client PRIVATE X11::X11)
else()
    message(FATAL_ERROR "O cliente suporta Windows e Linux (X11).")
endif()

if(MSVC)
    target_compile_options(lncomm-client PRIVATE /W4 /utf-8)
else()
    target_compile_options(lncomm-client PRIVATE -Wall -Wextra)
endif()

target_link_libraries(lncomm-client PRIVATE
    lncomm_common
    Qt6::Widgets
    Qt6::Network
    Qt6::Multimedia
)

install(TARGETS lncomm-client
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

# No Windows, "cmake --install" também copia as DLLs do Qt (requer Qt 6.5+).
if(WIN32 AND Qt6_VERSION VERSION_GREATER_EQUAL 6.5)
    set(deploy_options "")
    # No Qt 6.11, a captura e a reprodução de som ficam no próprio Qt Multimedia.
    # Os plugins de mídia (vídeo e arquivos compactados) não são usados e
    # dependem do Media Foundation, ausente nas edições N do Windows. Em versões
    # anteriores, em que isso não foi verificado, eles são mantidos.
    if(Qt6_VERSION VERSION_GREATER_EQUAL 6.11)
        set(deploy_options DEPLOY_TOOL_OPTIONS --skip-plugin-types multimedia --no-ffmpeg)
    endif()
    qt_generate_deploy_app_script(
        TARGET lncomm-client
        OUTPUT_SCRIPT deploy_script
        NO_UNSUPPORTED_PLATFORM_ERROR
        ${deploy_options}
    )
    install(SCRIPT ${deploy_script})
endif()

# Instalador do Windows: cmake --build <pasta> --target installer
#
# Só com MinGW, cujas bibliotecas são copiadas para a pasta do programa. Com o
# MSVC, o Qt inclui apenas o instalador do Visual C++ Redistributable, que
# deixaria o cliente dependente de bibliotecas instaladas no sistema.
if(MINGW AND Qt6_VERSION VERSION_GREATER_EQUAL 6.11)
    set(LNCOMM_ISCC "" CACHE FILEPATH
        "Compilador do Inno Setup, ISCC.exe (vazio = procura nas pastas padrão)")
    add_custom_target(installer
        COMMAND ${CMAKE_COMMAND}
            -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
            -DBINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}
            -DCONFIG=$<CONFIG>
            -DVERSION=${PROJECT_VERSION}
            -DOBJDUMP=${CMAKE_OBJDUMP}
            -DISCC=${LNCOMM_ISCC}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/BuildInstaller.cmake
        COMMENT "Gerando o instalador do Windows"
        USES_TERMINAL
        VERBATIM
    )
    add_dependencies(installer lncomm-client)
endif()
