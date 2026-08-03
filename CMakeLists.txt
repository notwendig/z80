cmake_minimum_required(VERSION 3.21)

project(Z80 VERSION 1.3.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

option(Z80_BUILD_SHARED "Build the shared Z80 library" ON)
option(Z80_BUILD_STATIC "Build the static Z80 library" ON)
option(Z80_ENABLE_IPO "Enable interprocedural optimization in Release builds" OFF)


if(Z80_ENABLE_IPO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT Z80_IPO_SUPPORTED OUTPUT Z80_IPO_ERROR)
endif()

if(NOT Z80_BUILD_SHARED AND NOT Z80_BUILD_STATIC)
    message(FATAL_ERROR "Enable at least one of Z80_BUILD_SHARED or Z80_BUILD_STATIC")
endif()

set(Z80_SOURCES
    src/Z80.cpp
    src/Z80Bus.cpp
    src/Z80dbg.cpp
    src/Z80Exception.cpp
)

set(Z80_PUBLIC_HEADERS
    src/Z80.h
    src/Z80Bus.h
    src/Z80Exception.h
)

function(z80_configure_target target kind)
    target_sources(${target} PRIVATE ${Z80_SOURCES} ${Z80_PUBLIC_HEADERS})
    target_compile_features(${target} PUBLIC cxx_std_20)
    target_compile_definitions(${target} PRIVATE Z80VERSION="${PROJECT_VERSION} ${kind}")
    target_include_directories(${target}
        PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
            $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/Z80>
    )
    set_target_properties(${target} PROPERTIES
        OUTPUT_NAME Z80
        VERSION ${PROJECT_VERSION}
        SOVERSION ${PROJECT_VERSION_MAJOR}
    )
    if(Z80_ENABLE_IPO AND Z80_IPO_SUPPORTED)
        set_property(TARGET ${target} PROPERTY
            INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
        set_property(TARGET ${target} PROPERTY
            INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO TRUE)
    endif()
endfunction()

if(Z80_BUILD_SHARED)
    add_library(Z80_shared SHARED)
    add_library(Z80::Shared ALIAS Z80_shared)
    set_target_properties(Z80_shared PROPERTIES EXPORT_NAME Shared)
    z80_configure_target(Z80_shared shared)
endif()

if(Z80_BUILD_STATIC)
    add_library(Z80_static STATIC)
    add_library(Z80::Static ALIAS Z80_static)
    set_target_properties(Z80_static PROPERTIES EXPORT_NAME Static)
    z80_configure_target(Z80_static static)
endif()

if(TARGET Z80_shared)
    add_library(Z80::Z80 ALIAS Z80_shared)
elseif(TARGET Z80_static)
    add_library(Z80::Z80 ALIAS Z80_static)
endif()

set(_z80_install_targets)
if(TARGET Z80_shared)
    list(APPEND _z80_install_targets Z80_shared)
endif()
if(TARGET Z80_static)
    list(APPEND _z80_install_targets Z80_static)
endif()

install(TARGETS ${_z80_install_targets}
    EXPORT Z80Targets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/Z80
)

install(FILES ${Z80_PUBLIC_HEADERS}
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/Z80
)

configure_package_config_file(
    cmake/Z80Config.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/Z80Config.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Z80
)

write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/Z80ConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

install(EXPORT Z80Targets
    FILE Z80Targets.cmake
    NAMESPACE Z80::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Z80
)

install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/Z80Config.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/Z80ConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Z80
)
