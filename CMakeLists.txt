cmake_minimum_required(VERSION 3.20)
project(RenewedOptimisation CXX RC)

# GTA SA is a 32-bit game: configure with -A Win32.
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "This mod must be built as 32-bit (use: cmake -A Win32)")
endif()

add_library(RenewedOptimisation SHARED src/main.cpp src/version.rc)
set_target_properties(RenewedOptimisation PROPERTIES SUFFIX ".asi" PREFIX "" CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_definitions(RenewedOptimisation PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
# /MT: the player needs no Visual C++ runtime.
target_compile_options(RenewedOptimisation PRIVATE /W4 /utf-8 /MT$<$<CONFIG:Debug>:d>)
