cmake_minimum_required(VERSION 3.20)
project(Prismriver LANGUAGES CXX)

# Shared engine headers for the 3DS ports.
add_library(touhou_ctr_renderer INTERFACE)
add_library(Prismriver::Engine ALIAS touhou_ctr_renderer)
add_library(Prismriver::Renderer ALIAS touhou_ctr_renderer)
target_include_directories(touhou_ctr_renderer INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(touhou_ctr_renderer INTERFACE cxx_std_20)
target_sources(touhou_ctr_renderer INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/src/UniformUpload.cpp")
target_link_options(touhou_ctr_renderer INTERFACE "LINKER:--wrap=C3D_UpdateUniforms")

find_package(Python3 REQUIRED COMPONENTS Interpreter)
# find_package results stay in this directory scope. Callers of the function below need both paths.
set(TOUHOU_CTR_RENDERER_DIR "${CMAKE_CURRENT_SOURCE_DIR}" CACHE INTERNAL "")
set(TOUHOU_CTR_PYTHON "${Python3_EXECUTABLE}" CACHE INTERNAL "")

# Assembles a sprite shader and embeds it in TARGET as <touhou_ctr/sprite_shader.hpp>,
# which defines the byte array touhou_ctr_sprite_shader.
#   COLOR rgba: vertex colors are already in PICA byte order.
#   COLOR bgra: vertex colors are D3D ARGB words, and the shader swaps red and blue.
function(touhou_ctr_add_sprite_shader TARGET)
    cmake_parse_arguments(ARG "" "COLOR" "" ${ARGN})
    if(ARG_COLOR STREQUAL "rgba")
        set(source "${TOUHOU_CTR_RENDERER_DIR}/shaders/sprite.v.pica")
    elseif(ARG_COLOR STREQUAL "bgra")
        set(source "${TOUHOU_CTR_RENDERER_DIR}/shaders/sprite_bgra.v.pica")
    else()
        message(FATAL_ERROR "touhou_ctr_add_sprite_shader: COLOR must be rgba or bgra")
    endif()
    set(generated "${CMAKE_CURRENT_BINARY_DIR}/touhou_ctr_generated")
    file(MAKE_DIRECTORY "${generated}/touhou_ctr")
    add_custom_command(OUTPUT "${generated}/touhou_ctr/sprite_shader.hpp"
        COMMAND "${CTR_PICASSO_EXE}" -o "${generated}/sprite.shbin" "${source}"
        COMMAND "${TOUHOU_CTR_PYTHON}" "${TOUHOU_CTR_RENDERER_DIR}/cmake/embed_shader.py"
            "${generated}/sprite.shbin" "${generated}/touhou_ctr/sprite_shader.hpp"
        DEPENDS "${source}" "${TOUHOU_CTR_RENDERER_DIR}/cmake/embed_shader.py" VERBATIM)
    target_sources(${TARGET} PRIVATE "${generated}/touhou_ctr/sprite_shader.hpp")
    target_include_directories(${TARGET} PRIVATE "${generated}")
    target_link_libraries(${TARGET} PRIVATE touhou_ctr_renderer)
endfunction()
