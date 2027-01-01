add_library(sandbox STATIC
  adapter.cpp
  atmosphere.cpp
  cave_gen.cpp
  crafting.cpp
  edit_store.cpp
  enso.cpp
  ephemeris.cpp
  geology.cpp
  interior.cpp
  interaction.cpp
  inventory.cpp
  landslides.cpp
  liquefaction.cpp
  material_physics.cpp
  power_grid.cpp
  prospect.cpp
  raycast.cpp
  recipes.cpp
  sandbox_file.cpp
  seasons.cpp
  sinkhole.cpp
  solar_system.cpp
  star_system.cpp
  surface_lod.cpp
  tectonics.cpp
  trees.cpp
  tunnel.cpp
  tunnel_mesh.cpp
  universe.cpp
  volcanoes.cpp
  vortex_rings.cpp
  swimming.cpp
  vehicle.cpp
)

target_include_directories(sandbox PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(sandbox PUBLIC cxx_std_20)

if (MSVC)
  target_compile_options(sandbox PRIVATE /W4 /permissive-)
  target_compile_options(sandbox PUBLIC /fp:precise)
else()
  target_compile_options(sandbox PRIVATE -Wall -Wextra -Wpedantic)
  target_compile_options(sandbox PUBLIC -ffp-contract=off -fno-fast-math)
endif()

if (BUILD_TESTING)
  add_executable(sandbox_tests tests/sandbox_tests.cpp)
  target_link_libraries(sandbox_tests PRIVATE sandbox)
  add_custom_command(TARGET sandbox_tests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${CMAKE_CURRENT_SOURCE_DIR}/recipes.txt"
      "$<TARGET_FILE_DIR:sandbox_tests>/recipes.txt"
  )
  add_test(NAME sandbox_tests COMMAND sandbox_tests)
  set_tests_properties(sandbox_tests PROPERTIES WORKING_DIRECTORY "$<TARGET_FILE_DIR:sandbox_tests>")
  add_executable(universe_tests tests/universe_tests.cpp)
  target_link_libraries(universe_tests PRIVATE sandbox)
  add_test(NAME universe_tests COMMAND universe_tests)
  set_tests_properties(universe_tests PROPERTIES WORKING_DIRECTORY "$<TARGET_FILE_DIR:universe_tests>")
  add_executable(vehicle_tests tests/vehicle_tests.cpp)
  target_link_libraries(vehicle_tests PRIVATE sandbox)
  add_test(NAME vehicle_tests COMMAND vehicle_tests)
  set_tests_properties(vehicle_tests PROPERTIES WORKING_DIRECTORY "$<TARGET_FILE_DIR:vehicle_tests>")
  add_executable(solar_system_tests tests/solar_system_tests.cpp)
  target_link_libraries(solar_system_tests PRIVATE sandbox)
  add_test(NAME solar_system_tests COMMAND solar_system_tests)
  set_tests_properties(solar_system_tests PROPERTIES WORKING_DIRECTORY "$<TARGET_FILE_DIR:solar_system_tests>")
endif()
