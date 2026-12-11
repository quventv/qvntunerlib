# The vcpkg triplet of the same name, built for the system the payload claims: vcpkg would otherwise
# compile for the system of the builder.
set(VCPKG_TARGET_ARCHITECTURE arm64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_CMAKE_SYSTEM_NAME Darwin)
set(VCPKG_OSX_ARCHITECTURES arm64)
set(VCPKG_ENV_PASSTHROUGH MACOSX_DEPLOYMENT_TARGET)
set(VCPKG_OSX_DEPLOYMENT_TARGET "$ENV{MACOSX_DEPLOYMENT_TARGET}")
# Map the vcpkg folder out of the ports.
# OpenSSL copies its flags into the binary.
if(DEFINED ENV{VCPKG_ROOT} AND NOT PORT STREQUAL "openssl")
    set(VCPKG_C_FLAGS "-ffile-prefix-map=$ENV{VCPKG_ROOT}=/vcpkg")
    set(VCPKG_CXX_FLAGS "${VCPKG_C_FLAGS}")
endif()
