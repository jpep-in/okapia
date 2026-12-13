# speedorun: runs Speedometer 4 unattended from Startup Items, built with Retro68.
# Copyright (C) 2026  Jonathan Pepin
# SPDX-License-Identifier: GPL-3.0-or-later
# scripts/build-speedorun.sh builds it once per toolchain and joins the two
# into one fat application.
cmake_minimum_required(VERSION 3.19)
project(speedorun C)
add_application(speedorun speedorun.c speedorun.r CREATOR SpRn)
target_compile_options(speedorun PRIVATE -O2 -Wall)
if(CMAKE_SYSTEM_NAME MATCHES RetroPPC)
    set_target_properties(speedorun PROPERTIES LINK_FLAGS "-Wl,-gc-sections")
else()
    set_target_properties(speedorun PROPERTIES LINK_FLAGS "-Wl,-gc-sections -Wl,--mac-single")
endif()
