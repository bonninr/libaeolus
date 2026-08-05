# ----------------------------------------------------------------------------
#
#  libaeolus - motor de organo aeolus, headless y sin JUCE.
#
#  Puerto del DSP de aeolus_plugin (Arthur Benilov, GPL-3.0) a una libreria
#  portable con una API C estable (include/aeolus_c_api.h).
#
#  Se puede usar de dos formas:
#
#    1. Standalone: configura y construye tambien las herramientas nativas
#       (aeolus-render, aeolus-capi-test).
#
#    2. Como subproyecto (add_subdirectory / submodulo git), que es como lo
#       consume aeolus-wasm. En ese caso las herramientas se desactivan solas
#       y solo se exportan los targets aeolus::core y aeolus::capi.
#
#  Copyright (C) 2026 aeolus-core contributors
#  Licensed under GPL-3.0
#
# ----------------------------------------------------------------------------

cmake_minimum_required(VERSION 3.16)

project(libaeolus VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# -O2 mantiene rapida la compilacion de la (enorme) unidad de BinaryData.
set(CMAKE_CXX_FLAGS_RELEASE "-O2")

# Somos subproyecto si alguien nos incluyo con add_subdirectory.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(AEOLUS_IS_TOP_LEVEL ON)
else()
    set(AEOLUS_IS_TOP_LEVEL OFF)
endif()

option(AEOLUS_BUILD_TOOLS "Construir aeolus-render y aeolus-capi-test" ${AEOLUS_IS_TOP_LEVEL})

# ----------------------------------------------------------------------------
# BinaryData: genera el namespace de recursos embebidos (compatible con JUCE)
# a partir de data/.

# binres tiene que ejecutarse en la maquina de compilacion. Al compilar cruzado
# (Emscripten) el binres compilado para el target no se puede ejecutar, asi que
# hay que pasar uno nativo por AEOLUS_BINRES. Ver aeolus-wasm/scripts/build.sh.
if(AEOLUS_BINRES)
    set(BINRES_COMMAND "${AEOLUS_BINRES}")
    set(BINRES_DEPENDS "${AEOLUS_BINRES}")
else()
    add_executable(binres tools/binres/binres.cpp)
    set(BINRES_COMMAND binres)
    set(BINRES_DEPENDS binres)
endif()

# De donde salen los recursos embebidos. Apuntarlo a un subconjunto es la unica
# forma de reducir la huella: EngineGlobal genera la onda de TODOS los modelos
# que encuentre en BinaryData, independientemente de que la config del organo
# los exponga o no. Con los 85 rangos completos el arranque se asienta sobre
# los 300 MB de RSS, muy por encima de lo que da un microcontrolador.
set(AEOLUS_DATA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/data"
    CACHE PATH "Directorio de recursos a embeber")

set(GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")

# Sin listar los recursos como dependencias, cambiar data/ no regenera nada y
# se compila contra un BinaryData obsoleto sin previo aviso.
file(GLOB_RECURSE AEOLUS_DATA_FILES CONFIGURE_DEPENDS "${AEOLUS_DATA_DIR}/*")

add_custom_command(
    OUTPUT
        "${GEN_DIR}/BinaryData.h"
        "${GEN_DIR}/BinaryData.cpp"
    COMMAND
        ${CMAKE_COMMAND} -E make_directory "${GEN_DIR}"
    COMMAND
        "${BINRES_COMMAND}" "${AEOLUS_DATA_DIR}" "${GEN_DIR}/BinaryData.h" "${GEN_DIR}/BinaryData.cpp"
    DEPENDS ${BINRES_DEPENDS} ${AEOLUS_DATA_FILES}
    COMMENT "Generando BinaryData desde ${AEOLUS_DATA_DIR}"
)

# ----------------------------------------------------------------------------
# Motor (C++): DSP original + shim de JUCE.

if(NOT EMSCRIPTEN)
    find_package(Threads REQUIRED)
endif()

file(GLOB AEOLUS_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/lib/aeolus/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/lib/aeolus/dsp/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/lib/aeolus/mts/*.cpp"
)

add_library(aeolus-core STATIC
    "${GEN_DIR}/BinaryData.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/lib/juce_slim/juce_slim.cpp"
    ${AEOLUS_SOURCES}
)

add_library(aeolus::core ALIAS aeolus-core)

target_include_directories(aeolus-core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/lib"
        "${GEN_DIR}"
)

target_compile_definitions(aeolus-core
    PUBLIC
        AEOLUS_MULTIBUS_OUTPUT=0
)

if(EMSCRIPTEN)
    # La build WASM es de un solo hilo: Worker ejecuta sus jobs en linea en vez
    # de en un hilo aparte. La convolucion debe quedarse sincrona, que es el
    # valor por defecto de la API C (aeolus_set_synchronous_convolution).
    target_compile_definitions(aeolus-core PUBLIC AEOLUS_NO_THREADS=1)

    # La tabla de IRs de engine.cpp inicializa miembros size_t desde los
    # `const int` de BinaryData. GCC avisa; clang lo convierte en error.
    # Preferimos bajar el aviso a tocar las fuentes DSP originales.
    target_compile_options(aeolus-core PRIVATE -Wno-c++11-narrowing)
else()
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS "10")
        # GCC < 10 deja std::filesystem en una libreria aparte.
        target_link_libraries(aeolus-core PUBLIC stdc++fs)
    endif()

    # Worker corre su cola de trabajos en un std::thread.
    target_link_libraries(aeolus-core PUBLIC Threads::Threads)

    # libMTSClient carga el master MTS-ESP con dlopen. Bajo Emscripten dlopen
    # es un stub que falla y libMTSClient cae a 12-TET solo, asi que alli no
    # hace falta nada.
    if(UNIX AND NOT APPLE)
        target_link_libraries(aeolus-core PUBLIC ${CMAKE_DL_LIBS})
    endif()
endif()

# ----------------------------------------------------------------------------
# API C: la frontera estable. Es lo unico que deberia consumir un cliente.

add_library(aeolus-capi STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/aeolus_c_api.cpp"
)

add_library(aeolus::capi ALIAS aeolus-capi)

target_include_directories(aeolus-capi
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
)

target_link_libraries(aeolus-capi PUBLIC aeolus-core)

# ----------------------------------------------------------------------------
# Herramientas nativas (solo en build standalone).

if(AEOLUS_BUILD_TOOLS AND NOT EMSCRIPTEN)

    add_executable(aeolus-render tools/render/render.cpp)
    target_link_libraries(aeolus-render PRIVATE aeolus-core)

    add_executable(aeolus-capi-test tools/capitest/capitest.c)
    # Un driver C enlazado contra libs C++ necesita el runtime de C++.
    set_target_properties(aeolus-capi-test PROPERTIES LINKER_LANGUAGE CXX)
    target_link_libraries(aeolus-capi-test PRIVATE aeolus-capi)

endif()
