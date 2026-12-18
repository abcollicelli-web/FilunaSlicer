# Filuna CAM - motor de laser e CNC do Filuna (programa separado, chamado pelo fatiador).
# Copyright (C) 2026 Filuna 3D. Licença: AGPL-3.0.
#
# Este projeto é compilado SOZINHO e não entra na compilação do Filuna Slicer:
#   cmake -S motores-cnc-e-laser/codigo -B build-cam -DCMAKE_BUILD_TYPE=Release
#   cmake --build build-cam -j
#   ctest --test-dir build-cam --output-on-failure
cmake_minimum_required(VERSION 3.16)
project(FilunaCAM VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(FILUNA_DEPS ${CMAKE_CURRENT_SOURCE_DIR}/../../deps_src)
find_package(PNG REQUIRED)
# O Clipper2 do fatiador usa o alocador do TBB (o fatiador já depende dele). Sem o TBB instalado (por
# exemplo num servidor só para testes), usa o substituto de compat/, que chama o malloc comum.
find_package(TBB QUIET COMPONENTS tbbmalloc)

# Bibliotecas abertas que já estão no repositório do fatiador.
add_library(filuna_cam_clipper2 STATIC
  ${FILUNA_DEPS}/clipper2/Clipper2Lib/src/clipper.engine.cpp
  ${FILUNA_DEPS}/clipper2/Clipper2Lib/src/clipper.offset.cpp
  ${FILUNA_DEPS}/clipper2/Clipper2Lib/src/clipper.rectclip.cpp)
target_include_directories(filuna_cam_clipper2 PUBLIC ${FILUNA_DEPS}/clipper2/Clipper2Lib/include)
if(TBB_FOUND)
  target_link_libraries(filuna_cam_clipper2 PRIVATE TBB::tbbmalloc)
else()
  message(STATUS "Filuna CAM: TBB não encontrado, usando compat/oneapi/tbb/scalable_allocator.h")
  target_include_directories(filuna_cam_clipper2 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/compat)
endif()

add_library(filuna_cam_core STATIC
  src/profiles.cpp src/svg_import.cpp src/shapes.cpp src/image.cpp
  src/planner.cpp src/gcode.cpp src/preview.cpp src/material_test.cpp
  src/maquina_virtual.cpp src/conexao.cpp src/envio.cpp)
target_include_directories(filuna_cam_core PUBLIC src ${FILUNA_DEPS} ${FILUNA_DEPS}/nanosvg)
target_link_libraries(filuna_cam_core PUBLIC filuna_cam_clipper2 PNG::PNG)
if(MSVC)
  target_compile_definitions(filuna_cam_core PUBLIC _USE_MATH_DEFINES NOMINMAX)
  target_compile_options(filuna_cam_core PRIVATE /utf-8 /W3)
else()
  target_compile_options(filuna_cam_core PRIVATE -Wall -Wextra)
endif()

add_executable(filuna-cam src/main.cpp)
target_link_libraries(filuna-cam PRIVATE filuna_cam_core)

option(FILUNA_CAM_TESTS "Compilar os testes" ON)
if(FILUNA_CAM_TESTS)
  enable_testing()
  add_executable(filuna-cam-testes tests/testes.cpp)
  target_link_libraries(filuna-cam-testes PRIVATE filuna_cam_core)
  target_compile_definitions(filuna-cam-testes PRIVATE
    FILUNA_CAM_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME unidade COMMAND filuna-cam-testes)
  add_test(NAME perfis COMMAND filuna-cam validar-perfis --perfis ${CMAKE_CURRENT_SOURCE_DIR}/profiles)
  add_test(NAME exemplos COMMAND ${CMAKE_COMMAND}
    -DCAM=$<TARGET_FILE:filuna-cam> -DDIR=${CMAKE_CURRENT_SOURCE_DIR} -DOUT=${CMAKE_CURRENT_BINARY_DIR}/saida
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/exemplos.cmake)
  if(NOT WIN32)
    add_test(NAME emulador COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/emulador.sh
      $<TARGET_FILE:filuna-cam> ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/saida-emulador)
  endif()
endif()
