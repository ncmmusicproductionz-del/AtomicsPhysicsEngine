add_library(sandbox STATIC
  adapter.cpp
  edit_store.cpp
  geology.cpp
  interaction.cpp
  inventory.cpp
  prospect.cpp
  raycast.cpp
  recipes.cpp
  sandbox_file.cpp
  tunnel.cpp
  tunnel_mesh.cpp
)

target_include_directories(sandbox PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(sandbox PUBLIC cxx_std_20)

if (MSVC)
  target_compile_options(sandbox PRIVATE /W4 /permissive-)
else()
  target_compile_options(sandbox PRIVATE -Wall -Wextra -Wpedantic)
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
endif()
