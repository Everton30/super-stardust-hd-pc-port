# Super Stardust HD para PC, por Everton1989.
#
# Adaptado do modelo de projeto do ps3recomp (templates/project/CMakeLists.txt).
# Copyright (c) 2026 Ned Heller / sp00nznet. Licença MIT: veja LICENCAS.md.
#
# O launcher, "Traduzir jogo.bat" e "Rodar testes.bat" fazem tudo. À mão, com windows, msys2 ou linux:
#   cmake --preset windows
#   cmake --build --preset windows --target teste_funcoes     (ou SuperStardustHD, com o jogo já traduzido, ou launcher)
#   ctest --preset windows
cmake_minimum_required(VERSION 3.28)
project(SuperStardustHD VERSION 1.1 LANGUAGES C CXX DESCRIPTION "Super Stardust HD para PC, por Everton1989")

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)   # nada aqui usa módulos do C++20, e a busca por eles lê cada arquivo duas vezes

# O jogo traduzido são centenas de arquivos: sem otimização, compila mais rápido e roda lento demais.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Debug, Release ou RelWithDebInfo" FORCE)
endif()

# ---------------------------------------------------------------------------
# O processador: com AVX2 e FMA, se este PC tiver. O src/processador.h explica.
# ---------------------------------------------------------------------------
if(NOT DEFINED NIVEL_DO_PROCESSADOR)
    try_run(TEM_V3 COMPILOU SOURCE_FROM_CONTENT processador.c
            "#include \"${CMAKE_CURRENT_SOURCE_DIR}/src/processador.h\"\nint main(void) { return !stardust_processador_v3(); }\n")
    if(COMPILOU AND TEM_V3 EQUAL 0)
        set(NIVEL "x86-64-v3")
    endif()
    set(NIVEL_DO_PROCESSADOR "${NIVEL}" CACHE STRING "-march do jogo e do ps3recomp. Vazio: qualquer PC com SSE4.1")
endif()
message(STATUS "Processador: ${NIVEL_DO_PROCESSADOR}")
if(NIVEL_DO_PROCESSADOR)
    set(PARA_O_PROCESSADOR "-march=${NIVEL_DO_PROCESSADOR}")
    set_source_files_properties(src/main.cpp PROPERTIES COMPILE_DEFINITIONS "STARDUST_V3")
endif()
set(PS3RECOMP_X86_LEVEL "${NIVEL_DO_PROCESSADOR}" CACHE STRING "" FORCE)

# ---------------------------------------------------------------------------
# ps3recomp
# ---------------------------------------------------------------------------
# A versão é fixa: uma mais nova pode mudar o que este projeto espera dela. Para trocar, mude o commit e rode os testes.
set(PS3RECOMP_COMMIT 3991301e4d8b164cc9d6bfa5c2c8d0eccb589cfd)
set(PS3RECOMP_DIR "" CACHE PATH "Pasta de um ps3recomp já baixado. Vazio: o CMake baixa a versão certa.")

include(FetchContent)
if(PS3RECOMP_DIR)
    get_filename_component(FETCHCONTENT_SOURCE_DIR_PS3RECOMP "${PS3RECOMP_DIR}" ABSOLUTE)
endif()
FetchContent_Declare(ps3recomp
    GIT_REPOSITORY https://github.com/soyjxck/ps3recomp.git
    GIT_TAG ${PS3RECOMP_COMMIT}
    GIT_CONFIG core.longpaths=true   # com o projeto numa pasta funda, há caminhos acima do limite de 260 do Windows
    EXCLUDE_FROM_ALL)
if(MINGW)
    set(ZLIB_USE_STATIC_LIBS ON)   # o programa pronto não pode depender das DLLs do MSYS2
endif()
if(WIN32)
    # Sozinho, o ps3recomp só lê controles do tipo Xbox no Windows. Com o SDL3, também os de PlayStation, os da Nintendo e
    # os genéricos. O launcher usa a mesma SDL3.dll. As partes de imagem e som ficam de fora, porque ninguém as usa aqui.
    set(PS3RECOMP_PAD_SDL3 ON CACHE BOOL "" FORCE)
    set(SDL_SHARED ON CACHE BOOL "" FORCE)
    foreach(PARTE SDL_STATIC SDL_TEST_LIBRARY SDL_AUDIO SDL_CAMERA SDL_GPU SDL_RENDER)
        set(${PARTE} OFF CACHE BOOL "" FORCE)
    endforeach()
    FetchContent_Declare(SDL3
        GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
        GIT_TAG release-3.4.22
        GIT_SHALLOW ON   # só esta versão, sem a história inteira do projeto
        GIT_CONFIG core.longpaths=true
        EXCLUDE_FROM_ALL
        OVERRIDE_FIND_PACKAGE)
else()
    option(SEM_VIDEO "No Linux: compilar sem imagem, só para testes" OFF)
    if(NOT SEM_VIDEO)
        set(PS3RECOMP_RSX_VULKAN ON CACHE BOOL "" FORCE)
    endif()
endif()
FetchContent_MakeAvailable(ps3recomp)
message(STATUS "ps3recomp: ${ps3recomp_SOURCE_DIR}")
# Para o traduzir_jogo.py saber onde estão as ferramentas e com que versão ele trabalha.
file(WRITE "${CMAKE_BINARY_DIR}/ps3recomp.txt" "${ps3recomp_SOURCE_DIR}\n${PS3RECOMP_COMMIT}\n")
# Os avisos de compilação do ps3recomp são de quem cuida dele. Aqui, milhares deles esconderiam os deste projeto.
target_compile_options(ps3recomp_runtime PRIVATE -w)
if(MINGW)
    # O desenho em D3D12 do ps3recomp foi escrito para o SDK da Microsoft.
    target_compile_options(ps3recomp_runtime PRIVATE "$<$<COMPILE_LANGUAGE:C>:-fms-extensions>")
    include(CheckCSourceCompiles)
    check_c_source_compiles("#include <windows.h>
        int main(void) { volatile LONG v = 0; WriteRelease(&v, 1); return (int)ReadAcquire(&v); }" MINGW_TEM_READACQUIRE)
    if(NOT MINGW_TEM_READACQUIRE)
        target_compile_options(ps3recomp_runtime PRIVATE
            "$<$<COMPILE_LANGUAGE:C>:SHELL:-include \"${CMAKE_CURRENT_SOURCE_DIR}/src/mingw_extra.h\">")
    endif()
endif()

if(NOT WIN32 AND NOT SEM_VIDEO)
    get_target_property(DEFINICOES ps3recomp_runtime INTERFACE_COMPILE_DEFINITIONS)
    if(NOT "PS3RECOMP_VULKAN_ENGINE_SDL=1" IN_LIST DEFINICOES)
        message(FATAL_ERROR "Faltam os arquivos de desenvolvimento do Vulkan, do glslang ou do SPIRV-Tools. O LEIA-ME.md "
                            "diz o que instalar.")
    endif()
endif()

find_package(Python3 3.10 COMPONENTS Interpreter REQUIRED)

# Alguns arquivos do ps3recomp entram em cópias ajustadas: os pontos do PS3, como os tiros da primeira arma, o AMD FSR 1 no
# Linux, o dump em qualquer pasta, um log menor e a troca de buffer do jogo. O ajustar_ps3recomp.py explica cada ajuste. A
# pasta do ps3recomp fica como está.
set(PARA "${CMAKE_BINARY_DIR}/ps3recomp_ajustado")
set(AJUSTES "${CMAKE_CURRENT_SOURCE_DIR}/ferramentas/ajustar_ps3recomp.py")
set(AJUSTADOS libs/video/cellGcmSys.c libs/video/rsx_draw_engine.c libs/video/rsx_vp_decompiler.c
              runtime/spu/spu_workload.c)
if(NOT WIN32)
    list(APPEND AJUSTADOS libs/video/rsx_vulkan_engine.c)
endif()
execute_process(COMMAND "${Python3_EXECUTABLE}" "${AJUSTES}" "${ps3recomp_SOURCE_DIR}" "${PARA}" COMMAND_ERROR_IS_FATAL ANY)
get_target_property(FONTES ps3recomp_runtime SOURCES)
foreach(CAMINHO IN LISTS AJUSTADOS)
    get_filename_component(ARQUIVO "${CAMINHO}" NAME)
    get_filename_component(PASTA "${ps3recomp_SOURCE_DIR}/${CAMINHO}" DIRECTORY)
    list(TRANSFORM FONTES REPLACE "^(.*/)?${ARQUIVO}$" "${PARA}/${ARQUIVO}")
    set_source_files_properties("${PARA}/${ARQUIVO}" TARGET_DIRECTORY ps3recomp_runtime PROPERTIES
        INCLUDE_DIRECTORIES "${PASTA};${ps3recomp_SOURCE_DIR}/runtime/platform")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ps3recomp_SOURCE_DIR}/${CAMINHO}")
endforeach()
set_target_properties(ps3recomp_runtime PROPERTIES SOURCES "${FONTES}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${AJUSTES}"
             "${ps3recomp_SOURCE_DIR}/libs/video/rsx_vulkan_encode.inc" "${ps3recomp_SOURCE_DIR}/runtime/ppu/ppu_fs.cpp")
if(NOT WIN32)
    set_source_files_properties("${PARA}/rsx_vulkan_engine.c" TARGET_DIRECTORY ps3recomp_runtime PROPERTIES
        COMPILE_DEFINITIONS PS3RECOMP_HAVE_VULKAN=1)
endif()

# A tabela que liga cada número (NID) à função do ps3recomp que responde por ele.
set(TABELA_NIDS "${CMAKE_CURRENT_BINARY_DIR}/ppu_hle_nids.cpp")
file(GLOB_RECURSE FONTES_HLE CONFIGURE_DEPENDS "${ps3recomp_SOURCE_DIR}/libs/*.c")
add_custom_command(
    OUTPUT "${TABELA_NIDS}"
    COMMAND "${Python3_EXECUTABLE}" "${ps3recomp_SOURCE_DIR}/tools/gen_hle_nids.py" --out "${TABELA_NIDS}" --all
    DEPENDS "${ps3recomp_SOURCE_DIR}/tools/gen_hle_nids.py" "${ps3recomp_SOURCE_DIR}/tools/nid_database.py" ${FONTES_HLE}
    COMMENT "Gerando a tabela de funções do ps3recomp")

# A parte do ps3recomp que inclui o ppu_recomp.h de cada jogo, e por isso é compilada aqui.
set(BASE_DO_JOGO
    "${ps3recomp_SOURCE_DIR}/runtime/ppu/ppu_loader.cpp"
    "${ps3recomp_SOURCE_DIR}/runtime/ppu/ppu_hle.cpp"
    "${PARA}/ppu_fs.cpp"
    "${ps3recomp_SOURCE_DIR}/runtime/ppu/ppu_sysprx.cpp"
    "${TABELA_NIDS}")
set_source_files_properties(${BASE_DO_JOGO} PROPERTIES COMPILE_OPTIONS "-w")

# O código deste port.
set(FONTES_DO_PORT
    src/arquivos.cpp
    src/funcoes.cpp
    src/fila_spurs.cpp
    src/tarefas_spu.cpp
    src/eventos_spu.cpp
    src/video.cpp
    src/psn.cpp
    src/sistema.cpp
    src/rede.cpp
    src/memoria.cpp
    src/opcoes.cpp
    src/teclado.cpp)
set_source_files_properties(src/teclado.cpp PROPERTIES INCLUDE_DIRECTORIES "${ps3recomp_SOURCE_DIR}/libs/input")

# O que o jogo e os testes têm em comum. `cabecalho` é a pasta do ppu_recomp.h.
function(preparar_programa alvo cabecalho)
    target_include_directories(${alvo} PRIVATE
        "${cabecalho}"
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${ps3recomp_SOURCE_DIR}/include"
        "${ps3recomp_SOURCE_DIR}/runtime/ppu"
        "${ps3recomp_SOURCE_DIR}/runtime/spu"
        "${ps3recomp_SOURCE_DIR}/runtime/memory"
        "${ps3recomp_SOURCE_DIR}/runtime/syscalls"
        "${ps3recomp_SOURCE_DIR}/runtime/platform"
        "${ps3recomp_SOURCE_DIR}/libs/video"
        "${ps3recomp_SOURCE_DIR}/templates/project")
    target_link_libraries(${alvo} PRIVATE ps3recomp_runtime)
    set_target_properties(${alvo} PROPERTIES LINKER_LANGUAGE CXX)
    if(WIN32)
        target_link_libraries(${alvo} PRIVATE dbghelp user32 gdi32 winmm)
    endif()
    if(MINGW)
        target_link_options(${alvo} PRIVATE -static)
    endif()
    # -fwrapv: a tradução escreve as contas do PowerPC como contas em C, e elas precisam dar a volta ao estourar. O
    # clang-cl só aceita essa opção depois de /clang:.
    # -Wno-deprecated-volatile: o cabeçalho da SPU do ps3recomp usa ++ em variável volatile.
    if(MSVC)
        target_compile_options(${alvo} PRIVATE /utf-8 /W3 /wd4100 /wd4244 /wd4267 /Zc:__cplusplus
                               /clang:-fwrapv -Wno-deprecated-volatile)
        target_compile_definitions(${alvo} PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(${alvo} PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-deprecated-volatile
                               -fno-strict-aliasing -fwrapv)
    endif()
endfunction()

# ---------------------------------------------------------------------------
# O jogo
# ---------------------------------------------------------------------------
set(TRADUZIDO_DIR "${CMAKE_CURRENT_SOURCE_DIR}/traduzido" CACHE PATH "O que o ps3recomp gerou a partir do EBOOT.ELF")

# O traduzir_jogo.py grava o pronto.txt só no fim, com a versão do ps3recomp que fez a tradução. Uma tradução pela metade
# ou feita por outra versão não é compilada: o cabeçalho dela não combinaria com o resto do programa.
set(TRADUZIDO_POR "")
if(EXISTS "${TRADUZIDO_DIR}/pronto.txt")
    file(STRINGS "${TRADUZIDO_DIR}/pronto.txt" TRADUZIDO_POR LIMIT_COUNT 1)
endif()

if(TRADUZIDO_POR STREQUAL PS3RECOMP_COMMIT)
    file(GLOB FONTES_TRADUZIDAS CONFIGURE_DEPENDS "${TRADUZIDO_DIR}/*.cpp")
    list(LENGTH FONTES_TRADUZIDAS QUANTAS)
    message(STATUS "Jogo traduzido: ${QUANTAS} arquivos")
    if(MSVC AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "O jogo traduzido precisa do Clang. Use: cmake --preset windows")
    endif()

    # Sem juntar por conta própria uma multiplicação e uma soma numa conta só, que arredonda diferente do PS3. As funções
    # inteiras da SPU mudam o jeito de arredondar enquanto rodam, e o compilador precisa saber disso.
    if(MSVC)
        set(PARA_O_CLANG "/clang:")
    endif()
    set(CONTAS_SEPARADAS "${PARA_O_CLANG}-ffp-contract=off")
    set(MUDA_O_ARREDONDAMENTO "${PARA_O_CLANG}-frounding-math")

    file(GLOB FONTES_SPU CONFIGURE_DEPENDS "${TRADUZIDO_DIR}/spu/*/spu_recomp.c")
    file(GLOB FUNCOES_INTEIRAS CONFIGURE_DEPENDS "${TRADUZIDO_DIR}/spu/*/spu_regions.c")
    list(LENGTH FONTES_SPU QUANTAS)
    message(STATUS "Programas de SPU: ${QUANTAS}")
    list(APPEND FONTES_SPU ${FUNCOES_INTEIRAS} "${TRADUZIDO_DIR}/spu/spu_workloads.c"
         "${TRADUZIDO_DIR}/spu/modulos_do_fmod.c" "${ps3recomp_SOURCE_DIR}/runtime/spu/spu_dispatch_mt.c")
    set_source_files_properties(${FONTES_SPU} PROPERTIES
        INCLUDE_DIRECTORIES "${ps3recomp_SOURCE_DIR}/runtime/spu"
        COMPILE_DEFINITIONS "SPU_USE_DISPATCH_MT;spu_stop=parar_spu"   # eventos_spu.cpp
        COMPILE_OPTIONS "-O2;-w;${PARA_O_PROCESSADOR};${CONTAS_SEPARADAS}")
    set_property(SOURCE ${FUNCOES_INTEIRAS} APPEND PROPERTY COMPILE_OPTIONS "${MUDA_O_ARREDONDAMENTO}")

    add_executable(SuperStardustHD src/main.cpp ${FONTES_DO_PORT} ${BASE_DO_JOGO} ${FONTES_TRADUZIDAS} ${FONTES_SPU})
    preparar_programa(SuperStardustHD "${TRADUZIDO_DIR}")

    # Código gerado: sem avisos, e com a raiz quadrada direto no processador, sem a biblioteca anotar os erros dela.
    set(SEM_OTIMIZAR "${CMAKE_CURRENT_SOURCE_DIR}/src/sem_otimizar.h")
    if(MSVC)
        set(OPCOES "/w;/bigobj;/clang:-fno-math-errno;/FI${SEM_OTIMIZAR}")
    else()
        set(OPCOES "-w;-fno-math-errno;-include;${SEM_OTIMIZAR}")
    endif()
    list(APPEND OPCOES "${PARA_O_PROCESSADOR}" "${CONTAS_SEPARADAS}")
    set_source_files_properties(${FONTES_TRADUZIDAS} PROPERTIES COMPILE_OPTIONS "${OPCOES}")

    if(WIN32)   # o ícone e a ficha do programa
        enable_language(RC)
        target_sources(SuperStardustHD PRIVATE src/jogo.rc)
        set_source_files_properties(src/jogo.rc PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/launcher")
    endif()

    # O programa pronto vai para a pasta bin. A versão é o último arquivo: com ela lá, o launcher sabe que está completo.
    if(WIN32)
        install(TARGETS SuperStardustHD RUNTIME DESTINATION bin)
        install(FILES $<TARGET_RUNTIME_DLLS:SuperStardustHD> DESTINATION bin)
    else()
        # As bibliotecas que outro Linux pode não ter vão junto, em bin/lib. As outras são as do sistema.
        set_target_properties(SuperStardustHD PROPERTIES INSTALL_RPATH "$ORIGIN/lib")
        install(TARGETS SuperStardustHD RUNTIME_DEPENDENCY_SET BIBLIOTECAS RUNTIME DESTINATION bin)
        install(RUNTIME_DEPENDENCY_SET BIBLIOTECAS PRE_INCLUDE_REGEXES "libSDL3|glslang|SPIRV" PRE_EXCLUDE_REGEXES ".*"
                LIBRARY DESTINATION bin/lib)
    endif()
    install(FILES versao.txt DESTINATION bin)
elseif(TRADUZIDO_POR)
    message(STATUS "Jogo traduzido: por outra versão do ps3recomp. Traduza de novo. Por enquanto, só há os testes.")
else()
    message(STATUS "Jogo traduzido: ainda não. Por enquanto, só há os testes.")
endif()

# ---------------------------------------------------------------------------
# O launcher. O projeto já vem com ele pronto. Para compilar de novo: cmake --build --preset windows --target launcher
# ---------------------------------------------------------------------------
if(WIN32)
    enable_language(RC)
    add_executable(launcher WIN32 EXCLUDE_FROM_ALL launcher/launcher_windows.c launcher/launcher.rc)
    set_target_properties(launcher PROPERTIES OUTPUT_NAME "Super Stardust HD - Everton1989")
    target_link_libraries(launcher PRIVATE gdi32 msimg32 ole32 uuid shell32 user32)
    if(MSVC)
        target_compile_options(launcher PRIVATE /utf-8)
        target_link_options(launcher PRIVATE /MANIFEST:NO)   # o do launcher.rc
    else()
        target_link_options(launcher PRIVATE -municode -static)
    endif()
else()
    find_package(SDL3 CONFIG QUIET)
    if(SDL3_FOUND)
        add_executable(launcher EXCLUDE_FROM_ALL launcher/launcher_linux.c)
        target_link_libraries(launcher PRIVATE SDL3::SDL3 m)
        target_include_directories(launcher PRIVATE "${ps3recomp_SOURCE_DIR}/libs/font" "${ps3recomp_SOURCE_DIR}/libs/codec")
        target_compile_definitions(launcher PRIVATE FONT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/launcher/linux/fonts")
        set_target_properties(launcher PROPERTIES C_EXTENSIONS ON
                              RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/launcher/linux")
    endif()
endif()

# ---------------------------------------------------------------------------
# Os testes das funções. Não usam nenhum arquivo do jogo.
# ---------------------------------------------------------------------------
option(TESTES "Compilar os testes" ON)
if(TESTES)
    enable_testing()
    # O ppu_recomp.h tem uma parte igual em todos os jogos, e é só dela que os testes precisam.
    set(CABECALHO_TESTE "${CMAKE_CURRENT_BINARY_DIR}/teste")
    file(MAKE_DIRECTORY "${CABECALHO_TESTE}")
    add_custom_command(
        OUTPUT "${CABECALHO_TESTE}/ppu_recomp.h" "${CABECALHO_TESTE}/smoke.elf"
        COMMAND "${Python3_EXECUTABLE}" "${ps3recomp_SOURCE_DIR}/tools/make_smoke_elf.py"
                --out "${CABECALHO_TESTE}/smoke.elf" --header "${CABECALHO_TESTE}/ppu_recomp.h"
        DEPENDS "${ps3recomp_SOURCE_DIR}/tools/make_smoke_elf.py" "${ps3recomp_SOURCE_DIR}/tools/ppu_lifter.py"
        COMMENT "Gerando o cabeçalho dos testes")

    add_executable(teste_funcoes testes/teste_funcoes.cpp ${FONTES_DO_PORT} ${BASE_DO_JOGO}
                   "${CABECALHO_TESTE}/ppu_recomp.h")
    preparar_programa(teste_funcoes "${CABECALHO_TESTE}")
    if(WIN32)   # o Windows procura a SDL3.dll ao lado do programa
        add_custom_command(TARGET teste_funcoes POST_BUILD COMMAND_EXPAND_LISTS
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_RUNTIME_DLLS:teste_funcoes>
                    $<TARGET_FILE_DIR:teste_funcoes>)
    endif()
    # O idioma muda o texto da janela de erro.
    add_test(NAME funcoes_em_portugues COMMAND teste_funcoes)
    add_test(NAME funcoes_em_ingles COMMAND teste_funcoes)
    set_tests_properties(funcoes_em_portugues PROPERTIES TIMEOUT 120 ENVIRONMENT "PS3_LANG=pt-br")
    set_tests_properties(funcoes_em_ingles PROPERTIES TIMEOUT 120 ENVIRONMENT "PS3_LANG=en")
endif()

# ---------------------------------------------------------------------------
# O Steam Deck. O SteamOS não tem compilador, então o jogo para ele é compilado no PC, pelo ferramentas/steam_deck.py. O
# que não depende do jogo já vem pronto em steam_deck/linux-x64.tar.xz: esta biblioteca e as que ela usa. Quem monta o pacote do
# port faz a biblioteca. Para jogar, ela não precisa ser feita.
# ---------------------------------------------------------------------------
option(BIBLIOTECA_DO_PORT "Compilar a parte do port que não depende do jogo" OFF)
if(BIBLIOTECA_DO_PORT)
    set(DISTRIBUIDOR "${ps3recomp_SOURCE_DIR}/runtime/spu/spu_dispatch_mt.c")
    set_source_files_properties("${DISTRIBUIDOR}" PROPERTIES
        INCLUDE_DIRECTORIES "${ps3recomp_SOURCE_DIR}/runtime/spu"
        COMPILE_DEFINITIONS "SPU_USE_DISPATCH_MT;spu_stop=parar_spu"
        COMPILE_OPTIONS "-O2;-w;${PARA_O_PROCESSADOR}")
    add_library(port STATIC src/main.cpp ${FONTES_DO_PORT} ${BASE_DO_JOGO} "${DISTRIBUIDOR}" "${CABECALHO_TESTE}/ppu_recomp.h")
    preparar_programa(port "${CABECALHO_TESTE}")
endif()
