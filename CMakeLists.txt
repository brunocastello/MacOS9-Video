cmake_minimum_required(VERSION 3.13)
project(MacOS9Video C)
set(CMAKE_C_STANDARD 99)
add_compile_options(-Wno-multichar -Wall)

add_application(VideoProbe probe/probe.c TYPE "APPL" CREATOR "VidP")
target_link_libraries(VideoProbe NameRegistryLib)
