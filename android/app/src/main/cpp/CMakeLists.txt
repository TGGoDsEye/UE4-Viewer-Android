cmake_minimum_required(VERSION 3.18)
project(uebridge CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# the engine (repo/core): no CLI on Android, scalar ACL math (no NEON/SSE intrinsics -> portable)
set(UECORE_BUILD_CLI OFF CACHE BOOL "" FORCE)
set(UECORE_ACL_SCALAR ON CACHE BOOL "" FORCE)
set(CORE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../../../../core)
add_subdirectory(${CORE_DIR} uecore_build)

add_library(uebridge SHARED ${CORE_DIR}/jni/uebridge.cpp)
target_link_libraries(uebridge uecore log)
