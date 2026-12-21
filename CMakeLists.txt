cmake_minimum_required(VERSION 3.24)
project(RTS_DSP_Pult LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

option(RTS_DSP_PULT_BUILD_OPENRTS_ARM "Build the native OpenRTS 0.75.1 dispatcher workstation" ON)

if(WIN32)
  add_subdirectory(pult)

  if(RTS_DSP_PULT_BUILD_OPENRTS_ARM)
    # Use the official 0.75.1 ARM and route/track parsers as the base.
    # Local dispatcher and RTS DSP integration will be developed here.
    set(OPENRTS_BUILD_VIEWER ON CACHE BOOL "" FORCE)
    set(OPENRTS_BUILD_GAME OFF CACHE BOOL "" FORCE)
    set(OPENRTS_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
    set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
    set(OPENRTS_ENABLE_GLFW ON CACHE BOOL "" FORCE)
    set(OPENRTS_ENABLE_WGPU ON CACHE BOOL "" FORCE)
    FetchContent_Declare(openrts_0751
      GIT_REPOSITORY https://github.com/SmileDoge/openRTS.git
      GIT_TAG v0.75.1
      GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(openrts_0751)
  endif()
else()
  message(FATAL_ERROR "RTS-DSP-Pult and the native OpenRTS ARM currently target Windows.")
endif()
