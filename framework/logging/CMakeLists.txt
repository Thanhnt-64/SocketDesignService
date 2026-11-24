cmake_minimum_required(VERSION 3.16)
project(IpcLog VERSION 1.0.0 LANGUAGES CXX)

if(NOT UNIX)
    message(FATAL_ERROR "IpcLog currently supports POSIX platforms")
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
find_package(Threads REQUIRED)

# BUILD_SHARED_LIBS selects shared/static; default is static.
add_library(ipc_logging src/Log.cpp)
add_library(IpcLog::Logging ALIAS ipc_logging)
set_target_properties(ipc_logging PROPERTIES
    EXPORT_NAME Logging OUTPUT_NAME ipc_logging
    VERSION ${PROJECT_VERSION} SOVERSION ${PROJECT_VERSION_MAJOR})
target_compile_features(ipc_logging PUBLIC cxx_std_17)
target_link_libraries(ipc_logging PUBLIC Threads::Threads)
target_include_directories(ipc_logging PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

set(ipclog_package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/IpcLog")
configure_package_config_file(cmake/IpcLogConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/IpcLogConfig.cmake"
    INSTALL_DESTINATION "${ipclog_package_dir}")
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/IpcLogConfigVersion.cmake"
    VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(TARGETS ipc_logging EXPORT IpcLogTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IpcLogTargets NAMESPACE IpcLog:: DESTINATION "${ipclog_package_dir}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/IpcLogConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IpcLogConfigVersion.cmake"
    DESTINATION "${ipclog_package_dir}")
