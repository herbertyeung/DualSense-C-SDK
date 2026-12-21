add_executable(dualsense_web web/codec.cpp ${DS5_PROTOCOL_SOURCES})
target_include_directories(dualsense_web PRIVATE include src)
set_target_properties(dualsense_web PROPERTIES
  OUTPUT_NAME dualsense
  SUFFIX ".wasm"
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/site")
target_link_options(dualsense_web PRIVATE
  --no-entry -sSTANDALONE_WASM=1 -sFILESYSTEM=0
  "-sEXPORTED_FUNCTIONS=_ds5_input,_ds5_decode,_ds5_output,_ds5_report,_ds5_encode")
foreach(asset index.html camp.css camp.js game.js scene.js interface.js orbit.js dualsense.js browser.js)
  configure_file(samples/camp/${asset} site/${asset} COPYONLY)
endforeach()

if(DS5_BUILD_TESTS)
  find_program(DS5_NODE node NO_CMAKE_FIND_ROOT_PATH REQUIRED)
  enable_testing()
  add_test(NAME rumble_presets COMMAND "${DS5_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/generate-rumble-presets.mjs" --check)
  add_test(NAME web_gamepad COMMAND "${DS5_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/web_gamepad.test.js")
  add_test(NAME web_codec COMMAND "${DS5_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/web_codec.test.js"
           "$<TARGET_FILE:dualsense_web>")
  add_test(NAME web_hid COMMAND "${DS5_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/web_hid.test.js"
           "$<TARGET_FILE:dualsense_web>")
  add_test(NAME web_effects COMMAND "${DS5_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/web_effects.test.js"
           "$<TARGET_FILE:dualsense_web>")
endif()
