if(EXISTS "${CURRENT_INSTALLED_DIR}/share/libressl/copyright"
    OR EXISTS "${CURRENT_INSTALLED_DIR}/share/boringssl/copyright")
    message(FATAL_ERROR "Can't build openssl if libressl/boringssl is installed. Please remove libressl/boringssl, and try install openssl again if you need it.")
endif()

if(VCPKG_TARGET_IS_EMSCRIPTEN)
    vcpkg_check_linkage(ONLY_STATIC_LIBRARY)
endif()

# Tongsuo is vendored as the submodule next to this port's overlay tree (Meta/CMake/vcpkg/Tongsuo).
# Build from a clean copy under buildtrees so the submodule working tree stays pristine and the NTLS
# patches below apply on every port build, on any host. (Copying instead of pointing SOURCE_PATH at
# the submodule also avoids $ENV{LADYBIRD_SOURCE_DIR}, which does not survive into vcpkg's port build
# workers on Windows.)
cmake_path(SET TONGSUO_SOURCE_DIR NORMALIZE "${CMAKE_CURRENT_LIST_DIR}/../../Tongsuo")
if(NOT EXISTS "${TONGSUO_SOURCE_DIR}/Configure")
    message(FATAL_ERROR "Tongsuo source not found at ${TONGSUO_SOURCE_DIR}; vendor it into Meta/CMake/vcpkg/Tongsuo first.")
endif()

set(SOURCE_PATH "${CURRENT_BUILDTREES_DIR}/src/tongsuo")
if(NOT EXISTS "${SOURCE_PATH}/Configure")
    file(REMOVE_RECURSE "${SOURCE_PATH}")
    file(COPY "${TONGSUO_SOURCE_DIR}/" DESTINATION "${SOURCE_PATH}")
    file(REMOVE_RECURSE "${SOURCE_PATH}/.git")
    # Ladybird 的 NTLS/GB-T 补丁只对"干净的 8.5.0 源码"生效; 若拷贝来源 (子模块
    # 工作树) 已带同样的修复 (按 GB/T 38636 注释探测), 跳过以免 patch 冲突。
    set(NEEDS_NTLS_PATCHES ON)
    if(EXISTS "${SOURCE_PATH}/ssl/record/methods/tls_common.c")
        file(READ "${SOURCE_PATH}/ssl/record/methods/tls_common.c" TLS_COMMON_SRC)
        if(TLS_COMMON_SRC MATCHES "GB/T 38636")
            set(NEEDS_NTLS_PATCHES OFF)
        endif()
    endif()
    if(NEEDS_NTLS_PATCHES)
        vcpkg_apply_patches(
            SOURCE_PATH "${SOURCE_PATH}"
            PATCHES
                0001-ladybird-ntls.patch
        )
    endif()
endif()

vcpkg_list(SET CONFIGURE_OPTIONS
    enable-static-engine
    enable-capieng
    enable-ntls
    no-tests
)

# https://github.com/openssl/openssl/blob/master/INSTALL.md#enable-ec_nistp_64_gcc_128
vcpkg_cmake_get_vars(cmake_vars_file)
include("${cmake_vars_file}")
if(VCPKG_DETECTED_CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$"
   AND VCPKG_TARGET_ARCHITECTURE MATCHES "^(x64|arm64|riscv64|ppc64le)$")
    vcpkg_list(APPEND CONFIGURE_OPTIONS enable-ec_nistp_64_gcc_128)
endif()

set(INSTALL_FIPS "")
if("fips" IN_LIST FEATURES)
    vcpkg_list(APPEND INSTALL_FIPS install_fips)
    vcpkg_list(APPEND CONFIGURE_OPTIONS enable-fips)
endif()

if(VCPKG_LIBRARY_LINKAGE STREQUAL "dynamic")
    vcpkg_list(APPEND CONFIGURE_OPTIONS shared)
else()
    vcpkg_list(APPEND CONFIGURE_OPTIONS no-shared no-module)
endif()

if(NOT "tools" IN_LIST FEATURES)
    vcpkg_list(APPEND CONFIGURE_OPTIONS no-apps)
endif()

if("weak-ssl-ciphers" IN_LIST FEATURES)
    vcpkg_list(APPEND CONFIGURE_OPTIONS enable-weak-ssl-ciphers)
endif()

if("ssl3" IN_LIST FEATURES)
    vcpkg_list(APPEND CONFIGURE_OPTIONS enable-ssl3)
    vcpkg_list(APPEND CONFIGURE_OPTIONS enable-ssl3-method)
endif()

if(DEFINED OPENSSL_USE_NOPINSHARED)
    vcpkg_list(APPEND CONFIGURE_OPTIONS no-pinshared)
endif()

if(OPENSSL_NO_AUTOLOAD_CONFIG)
    vcpkg_list(APPEND CONFIGURE_OPTIONS no-autoload-config)
endif()

if(VCPKG_TARGET_IS_WINDOWS AND NOT VCPKG_TARGET_IS_MINGW)
    include("${CMAKE_CURRENT_LIST_DIR}/windows/portfile.cmake")
    include("${CMAKE_CURRENT_LIST_DIR}/install-pc-files.cmake")
else()
    include("${CMAKE_CURRENT_LIST_DIR}/unix/portfile.cmake")
endif()

file(INSTALL "${CMAKE_CURRENT_LIST_DIR}/usage" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")

if (NOT "${VERSION}" MATCHES [[^([0-9]+)\.([0-9]+)\.([0-9]+)$]])
    message(FATAL_ERROR "Version regex did not match.")
endif()
set(OPENSSL_VERSION_MAJOR "${CMAKE_MATCH_1}")
set(OPENSSL_VERSION_MINOR "${CMAKE_MATCH_2}")
set(OPENSSL_VERSION_FIX "${CMAKE_MATCH_3}")
configure_file("${CMAKE_CURRENT_LIST_DIR}/vcpkg-cmake-wrapper.cmake.in" "${CURRENT_PACKAGES_DIR}/share/${PORT}/vcpkg-cmake-wrapper.cmake" @ONLY)

vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE.txt")
