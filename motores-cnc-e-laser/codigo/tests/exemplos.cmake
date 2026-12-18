# Roda os exemplos e compara o G-code com o guardado em tests/golden (o "gabarito").
# Para atualizar o gabarito depois de uma mudança conferida: cmake -DATUALIZAR=1 ... -P exemplos.cmake
file(MAKE_DIRECTORY ${OUT})
foreach(ex chaveiro-laser porta-copo-cnc foto-laser)
  execute_process(COMMAND ${CAM} gerar ${DIR}/exemplos/${ex}.json -o ${OUT}/${ex}.gcode
                  --previa ${OUT}/${ex}.svg --relatorio ${OUT}/${ex}.json --perfis ${DIR}/profiles
                  RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "O exemplo ${ex} falhou (saída ${rc}).")
  endif()
  if(ATUALIZAR)
    file(COPY ${OUT}/${ex}.gcode DESTINATION ${DIR}/tests/golden)
  else()
    execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files ${OUT}/${ex}.gcode ${DIR}/tests/golden/${ex}.gcode RESULT_VARIABLE diff)
    if(NOT diff EQUAL 0)
      message(FATAL_ERROR "O G-code do exemplo ${ex} mudou. Confira a diferença e, se estiver certa, atualize o gabarito.")
    endif()
  endif()
endforeach()
