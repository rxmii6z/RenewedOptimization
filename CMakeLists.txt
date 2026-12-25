cmake_minimum_required(VERSION 3.20)
project(RenewedOptimization CXX RC)

# GTA SA is a 32-bit game: configure with -A Win32.
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "This mod must be built as 32-bit (use: cmake -A Win32)")
endif()

add_library(RenewedOptimization SHARED src/main.cpp src/version.rc)
set_target_properties(RenewedOptimization PROPERTIES SUFFIX ".asi" PREFIX "" CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_definitions(RenewedOptimization PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
# /MT: the player needs no Visual C++ runtime.
target_compile_options(RenewedOptimization PRIVATE /W4 /utf-8 /MT$<$<CONFIG:Debug>:d>)
