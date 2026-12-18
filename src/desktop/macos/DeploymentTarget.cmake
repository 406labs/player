# Player supports macOS 15.0 and later, so its own binaries are built for 15.0 on any Mac.
# Include before the first project(). A release check names its target, which takes precedence.
# project() caches an empty value when nothing names one, so a build directory from before
# this file holds that. Empty counts as unset.
if(CMAKE_HOST_APPLE AND "${CMAKE_OSX_DEPLOYMENT_TARGET}" STREQUAL "")
    set(deployment_target "$ENV{MACOSX_DEPLOYMENT_TARGET}")
    if(deployment_target STREQUAL "")
        set(deployment_target "15.0")
    endif()
    set(CMAKE_OSX_DEPLOYMENT_TARGET "${deployment_target}" CACHE STRING "Minimum macOS version" FORCE)
endif()
