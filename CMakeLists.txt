cmake_minimum_required(VERSION 3.13)
project(MacOS9Video C)
set(CMAKE_C_STANDARD 99)
add_compile_options(-Wno-multichar -Wall)

# the driver as an ndrv: no runtime library, linked as classicvirtio does (driver/ndrv.lds, MIT)
add_library(snowy SHARED driver/snowy.c)
target_compile_options(snowy PRIVATE -Os -ffunction-sections -fdata-sections -fno-builtin -fno-tree-loop-distribute-patterns)
set_target_properties(snowy PROPERTIES
    LINK_FLAGS "-T ${CMAKE_CURRENT_SOURCE_DIR}/driver/ndrv.lds -Wl,-bE:${CMAKE_CURRENT_SOURCE_DIR}/driver/ndrv.exp -Wl,--gc-sections -Wl,--gc-keep-exported")
target_link_libraries(snowy DriverServicesLib NameRegistryLib VideoServicesLib)
add_custom_command(OUTPUT snowy.pef COMMAND ${MAKE_PEF} libsnowy.so -o snowy.pef DEPENDS snowy)
add_custom_target(snowypef ALL DEPENDS snowy.pef)

add_application(DriverTest drvtest/drvtest.c TYPE "APPL" CREATOR "VidD")
target_link_libraries(DriverTest NameRegistryLib DriverServicesLib VideoServicesLib)

add_application(VideoProbe probe/probe.c TYPE "APPL" CREATOR "VidP")
target_link_libraries(VideoProbe NameRegistryLib)

add_application(DriverCheck check/check.c TYPE "APPL" CREATOR "VidC")

add_application(ColorFix check/colorfix.c TYPE "APPL" CREATOR "VidF")
target_link_libraries(ColorFix NameRegistryLib DriverServicesLib VideoServicesLib)

add_application(ScaleTest check/scaletest.c TYPE "APPL" CREATOR "VidS")
target_link_libraries(ScaleTest NameRegistryLib DriverServicesLib VideoServicesLib)
