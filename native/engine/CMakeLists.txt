# Linux and macOS engine target. Windows keeps using native/build.bat.
include(CheckCXXCompilerFlag)
find_package(Vulkan REQUIRED)
find_package(OpenGL REQUIRED)
find_package(PkgConfig REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(Threads REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
pkg_check_modules(SDL2_IMAGE REQUIRED IMPORTED_TARGET SDL2_image)
pkg_check_modules(FREETYPE REQUIRED IMPORTED_TARGET freetype2)

find_program(GLSLC NAMES glslc HINTS ENV VULKAN_SDK PATH_SUFFIXES bin REQUIRED)

set(ENGINE_GEN "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(ENGINE_TOOLS "${CMAKE_CURRENT_SOURCE_DIR}/../cmake")
set(ENGINE_SHADERS "${CMAKE_CURRENT_SOURCE_DIR}/shaders")

file(GLOB SHADER_SOURCES "${ENGINE_SHADERS}/*.comp" "${ENGINE_SHADERS}/*.vert" "${ENGINE_SHADERS}/*.frag")
set(MENU_PICTURES
  "${CMAKE_CURRENT_SOURCE_DIR}/../menu/1.jpg" "${CMAKE_CURRENT_SOURCE_DIR}/../menu/2.jpg"
  "${CMAKE_CURRENT_SOURCE_DIR}/../menu/3.jpg" "${CMAKE_CURRENT_SOURCE_DIR}/../menu/4.jpg"
  "${CMAKE_CURRENT_SOURCE_DIR}/../menu/5.jpg" "${CMAKE_CURRENT_SOURCE_DIR}/../menu/6.jpg"
  "${CMAKE_CURRENT_SOURCE_DIR}/../menu/7.jpg" "${CMAKE_CURRENT_SOURCE_DIR}/../menu/8.jpg"
  "${CMAKE_CURRENT_SOURCE_DIR}/../menu/9.jpg" "${CMAKE_CURRENT_SOURCE_DIR}/../menu/sandbox.jpg"
  "${CMAKE_CURRENT_SOURCE_DIR}/../menu/survival.jpg")

add_custom_command(
  OUTPUT "${ENGINE_GEN}/shaders.h"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${ENGINE_GEN}"
  COMMAND "${Python3_EXECUTABLE}" "${ENGINE_TOOLS}/compile_shaders.py" "${GLSLC}" "${ENGINE_SHADERS}" "${ENGINE_GEN}"
  DEPENDS "${ENGINE_TOOLS}/compile_shaders.py" ${SHADER_SOURCES}
  COMMENT "Compiling Vulkan shaders"
  VERBATIM
)

add_custom_command(
  OUTPUT "${ENGINE_GEN}/native_resources.cpp"
  COMMAND "${Python3_EXECUTABLE}" "${ENGINE_TOOLS}/embed_resources.py"
          "${ENGINE_GEN}/native_resources.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/../menu"
  DEPENDS "${ENGINE_TOOLS}/embed_resources.py" ${MENU_PICTURES}
  COMMENT "Embedding menu pictures"
  VERBATIM
)
set_source_files_properties("${ENGINE_GEN}/native_resources.cpp" PROPERTIES GENERATED TRUE)

add_custom_target(EngineShaders DEPENDS "${ENGINE_GEN}/shaders.h")

set(ATOMICS_ENGINE_SOURCES
  app.cpp
  ../src/main_linux.cpp
  ../src/glload.cpp
  "${ENGINE_GEN}/native_resources.cpp"
)
set(ATOMICS_MAC_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../platform/platform_mac.mm")
if(APPLE)
  list(APPEND ATOMICS_ENGINE_SOURCES "${ATOMICS_MAC_SOURCE}")
endif()

add_executable(AtomicsEngine ${ATOMICS_ENGINE_SOURCES})
add_dependencies(AtomicsEngine EngineShaders)

target_compile_features(AtomicsEngine PRIVATE cxx_std_20)
set_target_properties(AtomicsEngine PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
if(APPLE)
  set_target_properties(AtomicsEngine PROPERTIES OBJCXX_STANDARD 20 OBJCXX_STANDARD_REQUIRED ON)
  set_source_files_properties("${ATOMICS_MAC_SOURCE}" PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endif()
target_compile_options(AtomicsEngine PRIVATE -O2 -ffp-contract=off -fno-fast-math)
check_cxx_compiler_flag("-ffp-model=precise" ATOMICS_HAVE_FP_MODEL)
if(ATOMICS_HAVE_FP_MODEL)
  target_compile_options(AtomicsEngine PRIVATE -ffp-model=precise)
endif()
target_include_directories(AtomicsEngine PRIVATE
  "${ENGINE_GEN}"
  "${CMAKE_CURRENT_SOURCE_DIR}/../platform"
  ${Vulkan_INCLUDE_DIRS}
)
target_link_libraries(AtomicsEngine PRIVATE
  sandbox
  Vulkan::Vulkan
  OpenGL::GL
  PkgConfig::SDL2
  PkgConfig::SDL2_IMAGE
  PkgConfig::FREETYPE
  Threads::Threads
)
if(APPLE)
  target_link_libraries(AtomicsEngine PRIVATE
    "-framework Cocoa"
    "-framework QuartzCore"
    "-framework Metal"
    "-framework Foundation"
  )
else()
  target_link_libraries(AtomicsEngine PRIVATE
    ${CMAKE_DL_LIBS}
    m
  )
endif()
