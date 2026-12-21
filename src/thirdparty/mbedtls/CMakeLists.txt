# mbedTLS 3.6.8（vendored，Apache-2.0）
#
# 仅纳入 include/ 与 library/（库源码），不纳入 upstream 的 tests/、programs/、
# framework/（测试框架子模块）与 3rdparty/everest、3rdparty/p256-m 子模块。
#
# 为什么不用 upstream 顶层 CMakeLists.txt：
# upstream 3.6 顶层脚本无条件 add_subdirectory(framework/3rdparty/pkgconfig)，
# 其中 framework 与 3rdparty 下两个目录是 git 子模块（测试框架/示例），缺失即
# FATAL_ERROR。直接复用 library/CMakeLists.txt 是 upstream 明确支持的用法
#（见该文件开头：Set the project root directory if it's not already defined,
# as may happen if the library folder is included directly by a parent project,
# without including the top level CMakeLists.txt）。
set(MBEDTLS_DIR ${CMAKE_CURRENT_SOURCE_DIR})

# 静态库由 library/CMakeLists.txt 内 USE_STATIC_MBEDTLS_LIBRARY=ON 默认开启，
# 目标名：mbedtls / mbedx509 / mbedcrypto（MBEDTLS_TARGET_PREFIX 为空）。
include(GNUInstallDirs)
add_subdirectory(library)
