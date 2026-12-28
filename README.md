# marinholab_sas_core

> ROS-free C++ core of the SmartArmStack.
> This repository holds the pure C++ part of
> [SmartArmStack/sas_core](https://github.com/SmartArmStack/sas_core):
> everything that does not depend on ROS2 and does not depend on pybind11.
>
> More information about SmartArmStack is available in
> [smartarmstack.github.io](https://smartarmstack.github.io/).

## Installation

The supported installation is the [SmartArmStack apt repository](https://smartarmstack.github.io/),
which provides the pre-built `libmarinholab-sas-core` package
(LGPL, `amd64` and `arm64`):

```bash
curl -s --compressed "https://smartarmstack.github.io/smart_arm_stack_ROS2/KEY.gpg" \
| gpg --dearmor \
| sudo tee /etc/apt/trusted.gpg.d/smartarmstack_lgpl.gpg >/dev/null
sudo curl -s --compressed -o /etc/apt/sources.list.d/smartarmstack_lgpl.list \
"https://smartarmstack.github.io/smart_arm_stack_ROS2/smartarmstack_lgpl.list"
sudo apt update
sudo apt-get install libmarinholab-sas-core
```

The package depends on `libdqrobotics` (from the DQ Robotics PPA, see
[Prerequisites](#prerequisites)) and installs the shared library, the
headers under `/usr/include/marinholab/sas/core/` and the CMake package
configuration, so consumers can `find_package(marinholab_sas_core)`.
Keep it up to date with
`sudo apt-get update && sudo apt-get upgrade libmarinholab-sas-core`.

Building from source is described in [Building (CMake)](#building-cmake);
the full list of SmartArmStack packages is on
[smartarmstack.github.io](https://smartarmstack.github.io/).

## Contents

- `include/marinholab/sas/core/` — public C++ headers
  (namespace `marinholab::sas::core`).
- `src/` — library implementation.
- `examples/` — C++ example programs (built by default).
- `tests/` — unit tests (GoogleTest, not built by default).
- `docker/` — `ubuntu:noble` build environment and full test pipeline.
- `debian/` — Debian packaging (native source package).
- `tools/version.sh` — rolling version computation.

The library depends on **Eigen3** and **dqrobotics**.

## Versioning

The project uses a rolling `YY.MM.NNNN` version, e.g. `26.12.0029`:

- `YY.MM` — the current month (e.g. `26.12` for December 2026).
- `NNNN` — the number of all commits, with leading zeros. It needs no tag
  and does not start again in a new month.

The version is computed at build time by `tools/version.sh`. It needs the
complete git history, and stops with an error in a shallow clone, where the
number would be too low. Without git, set the number of commits in the environment variable `SAS_CPP_NN`.

## Platform compatibility

- **Ubuntu / Linux** — full support, including the real-time scheduling
  (`ThreadManager` priorities, CPU affinity) and the `SCHED_FIFO` example.
- **macOS** — builds and runs. Real-time scheduling degrades gracefully:
  `ThreadManager::apply_priority()` / `apply_cpu_affinity()` are Linux-only
  (guarded by `#ifdef __linux__`), and the `SCHED_FIFO` example falls back to
  default scheduling.
- **Windows** — the library builds. The POSIX-only parts of `ThreadManager`
  are guarded, and the `SCHED_FIFO` example compiles to a no-op timing loop.
  `Clock` uses a high-resolution timer, which needs Windows 10, version 1803,
  or newer. Without it, the sampling times are at least 15.6 ms by default.
  Build `dqrobotics` from source with vcpkg (its CMake expects the vcpkg
  toolchain).

> [!NOTE]
> The Debian package is only produced on Ubuntu. On macOS/Windows use CMake
> directly or `FetchContent`.

## Building (CMake)

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

- A **shared** library (`libmarinholab_sas_core.so`) is built by default
  (the standard CMake `BUILD_SHARED_LIBS` variable).
- For a **static** library instead: `cmake -B build -DBUILD_SHARED_LIBS=OFF`.
- Example executables are built by default; disable with
  `-DMARINHO_LAB_SAS_CORE_BUILD_EXAMPLES=OFF`.
- The unit tests need GoogleTest (`apt-get install libgtest-dev`,
  `brew install googletest` or `vcpkg install gtest`). Build and run them with:

  ```bash
  cmake -B build -DMARINHO_LAB_SAS_CORE_BUILD_TESTS=ON
  cmake --build build -j
  ctest --test-dir build --output-on-failure
  ```

### Prerequisites

- Eigen3:
  - Ubuntu: `apt-get install libeigen3-dev`
  - macOS: `brew install eigen`
  - Windows: `vcpkg install eigen3`
- dqrobotics:
  - Ubuntu: from the DQ Robotics PPA
    (`add-apt-repository ppa:dqrobotics-dev/development && apt-get install libdqrobotics`)
  - macOS / Windows: build from
    [dqrobotics/cpp](https://github.com/dqrobotics/cpp) with CMake
    (`cmake -S cpp -B cpp/build && cmake --build cpp/build && cmake --install cpp/build`)
- Note: the dqrobotics headers use `<Eigen/Dense>` without the `eigen3/`
  prefix; if that does not resolve on your system, create the symlink
  `ln -s /usr/include/eigen3/Eigen /usr/include/Eigen` (Ubuntu only).

### Using it from another CMake project

```cmake
find_package(marinholab_sas_core REQUIRED)
target_link_libraries(your_target marinholab::sas::core)
```

```cpp
#include <marinholab/sas/core/sas_clock.hpp>

marinholab::sas::core::Clock clock(0.01);
```

Or as a subdirectory / FetchContent dependency:

```cmake
include(FetchContent)
FetchContent_Declare(
    marinholab_sas_core
    GIT_REPOSITORY https://github.com/MarinhoLab/sas_cpp.git
    GIT_TAG        main
)
FetchContent_MakeAvailable(marinholab_sas_core)

target_link_libraries(your_target marinholab::sas::core)
```

## Examples

Run them after building (all are bounded; they exit on their own):

```bash
./build/sas_core_example
./build/sas_clock_example
./build/sas_clock_sched_fifo_example
./build/thread_manager_example
./build/sas_robot_driver_example
```

## Debian package

Build the `.deb` with the usual command:

```bash
bash tools/bump-changelog.sh   # align the changelog with the rolling version
dpkg-buildpackage -us -uc -b
```

This produces `../libmarinholab-sas-core_<version>_<arch>.deb` containing the
shared library, the headers under `/usr/include/marinholab/sas/core/` and the
CMake package configuration under `/usr/lib/cmake/marinholab_sas_core/`, so
installed consumers can `find_package(marinholab_sas_core)`.

## Docker

A full build-and-test environment on `ubuntu:noble` (CMake build, running all
examples, the static-library toggle, and the Debian package) lives in
`docker/`:

```bash
cd docker
export SAS_CPP_NN=$(git rev-list HEAD --count)   # for the version, the image has no git
docker compose build
docker compose run --rm marinholab_sas_core
```