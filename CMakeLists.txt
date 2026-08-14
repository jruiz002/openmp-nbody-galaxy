cmake_minimum_required(VERSION 3.15)
project(galaxia_nbody_screensaver C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

find_package(SDL2 REQUIRED)
find_package(OpenMP REQUIRED)

add_executable(screensaver
    src/main.c
    src/physics.c
    src/render.c
)

target_compile_options(screensaver PRIVATE
    $<$<C_COMPILER_ID:MSVC>:/W4>
    $<$<NOT:$<C_COMPILER_ID:MSVC>>:-Wall -Wextra>
)

# El paquete SDL2 expone targets modernos (SDL2::SDL2) en instalaciones via
# vcpkg/CMake config recientes, pero algunas distribuciones (p. ej. Homebrew)
# solo definen las variables clasicas SDL2_INCLUDE_DIRS/SDL2_LIBRARIES.
# Soportamos ambos casos para que el mismo CMakeLists.txt sirva en macOS,
# Linux y Windows.
if(TARGET SDL2::SDL2)
    target_link_libraries(screensaver PRIVATE SDL2::SDL2)
else()
    target_include_directories(screensaver PRIVATE ${SDL2_INCLUDE_DIRS})
    target_link_libraries(screensaver PRIVATE ${SDL2_LIBRARIES})
endif()

if(WIN32 AND TARGET SDL2::SDL2main)
    target_link_libraries(screensaver PRIVATE SDL2::SDL2main)
endif()

target_link_libraries(screensaver PRIVATE OpenMP::OpenMP_C)

if(NOT WIN32)
    target_link_libraries(screensaver PRIVATE m)
endif()

# En Windows, vcpkg copia automaticamente SDL2.dll junto al ejecutable si se
# usa VCPKG_APPLOCAL_DEPS (activado por defecto). Este mensaje ayuda a
# diagnosticar si el .dll no aparece junto al .exe generado.
if(WIN32)
    message(STATUS "Windows detectado: asegurate de compilar con el toolchain de vcpkg para que SDL2.dll se copie junto al ejecutable.")
endif()
