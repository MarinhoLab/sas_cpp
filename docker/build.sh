#!/usr/bin/env bash
# Full build + test pipeline for marinholab_sas_core:
#   1. CMake build (shared library, the default)
#   2. Run the unit tests and all example executables
#   3. Run the unit tests again with the address and undefined behaviour sanitizers
#   4. CMake build with the static-library toggle (-DBUILD_SHARED_LIBS=OFF)
#   5. Debian package via the usual dpkg-buildpackage -us -uc -b
#   6. Install the .deb and build a downstream consumer via find_package
#   7. Upgrade to the library of the next month (docker/test_upgrade.sh)
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT="${PWD}"

echo "=== Version: $(bash tools/version.sh) ==="

# --- 1+2: shared build (default), unit tests and examples ---
cmake -B build -DCMAKE_BUILD_TYPE=Release -DMARINHO_LAB_SAS_CORE_BUILD_TESTS=ON
cmake --build build -j"$(nproc)"
ls -la build/libmarinholab_sas_core.so*
echo "=== Unit tests ==="
ctest --test-dir build --output-on-failure --no-tests=error

for example in sas_core_example sas_clock_example sas_clock_sched_fifo_example \
               thread_manager_example sas_robot_driver_example; do
    echo "=== Running ${example} ==="
    timeout 120 "build/${example}"
done

# --- 3: unit tests with sanitizers ---
echo "=== Unit tests with the address and undefined behaviour sanitizers ==="
# EIGEN_MALLOC_ALREADY_ALIGNED: Eigen changes its allocator when it sees the address
# sanitizer, and could then not free the matrices that libdqrobotics allocated.
cmake -B build-san -DCMAKE_BUILD_TYPE=Debug -DMARINHO_LAB_SAS_CORE_BUILD_EXAMPLES=OFF \
      -DMARINHO_LAB_SAS_CORE_BUILD_TESTS=ON \
      -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer -DEIGEN_MALLOC_ALREADY_ALIGNED=1"
cmake --build build-san -j"$(nproc)"
ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
    ctest --test-dir build-san --output-on-failure --no-tests=error

# --- 4: static build toggle ---
echo "=== Static build (-DBUILD_SHARED_LIBS=OFF) ==="
cmake -B build-static -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF
cmake --build build-static -j"$(nproc)"
ls -la build-static/libmarinholab_sas_core.a
"build-static/sas_core_example"

# --- 5: Debian package ---
echo "=== Debian package ==="
bash tools/bump-changelog.sh
dpkg-buildpackage -us -uc -b
ls -la ../*.deb
DEB="$(realpath "$(ls ../*.deb | head -n1)")"

# --- 6: install + downstream consumer ---
echo "=== Installing ${DEB} ==="
dpkg -i "${DEB}"
dpkg -L libmarinholab-sas-core | grep -E "libmarinholab|cmake/marinholab|include/marinholab" | head -20

echo "=== Downstream consumer (find_package + marinholab::sas::core) ==="
rm -rf /tmp/sas_consumer && mkdir -p /tmp/sas_consumer && cd /tmp/sas_consumer
cat > main.cpp <<'EOF'
#include <marinholab/sas/core/sas_clock.hpp>
#include <marinholab/sas/core/eigen3_std_conversions.hpp>
#include <iostream>

int main()
{
    marinholab::sas::core::Clock clock(0.01, false);
    clock.init();
    for (int i = 0; i < 3; i++)
        clock.update_and_sleep();
    std::cout << "consumer OK: elapsed=" << clock.get_elapsed_time_sec()
              << std::endl;
    return 0;
}
EOF
cat > CMakeLists.txt <<'EOF'
cmake_minimum_required(VERSION 3.16)
project(consumer CXX)
find_package(marinholab_sas_core REQUIRED)
add_executable(consumer main.cpp)
target_link_libraries(consumer marinholab::sas::core)
EOF
cmake -B b .
cmake --build b
./b/consumer

# --- 7: upgrades ---
echo "=== Upgrade to the library of the next month ==="
bash "${ROOT}/docker/test_upgrade.sh" "${DEB}"

echo "=== ALL CHECKS PASSED ==="
