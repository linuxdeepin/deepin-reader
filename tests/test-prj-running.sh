#!/bin/bash

# SPDX-FileCopyrightText: 2023-2026 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later

set -u

export builddir=build-ut
export reportdir=build-ut
export scriptdir="$(cd "$(dirname "$0")" && pwd)"
export projectdir="$(cd "${scriptdir}/.." && pwd)"

build_path="${projectdir}/${builddir}"
report_path="${projectdir}/${reportdir}"

# Fresh build directory to ensure a clean coverage run
rm -rf "${build_path}"
mkdir -p "${build_path}"

# Fresh report directory
rm -rf "${report_path}"
mkdir -p "${report_path}"

cd "${build_path}"

# ---- 依赖补齐：Qt6 Core5Compat ----
# debian/control 中 qt6-5compat-dev | libqt5x11extras5-dev 为 alternative 依赖，
# pbuilder-satisfydepends 对 alternative 的策略是任一分支满足即通过（CI 容器
# 预装 Qt5 侧 libqt5x11extras5-dev），因此不会主动安装 qt6-5compat-dev；而
# CMakeLists.txt:205 在 Qt6 构建下硬需要 Qt6Core5Compat，缺失时 CMake 配置
# 失败（Gerrit-unittest-check #1154/#1155 实锤）。
# 已有该组件的环境（桌面/集群）自动跳过，零副作用；安装失败仅提示。
if ls /usr/lib/*/cmake/Qt6Core5Compat/Qt6Core5CompatConfig.cmake >/dev/null 2>&1; then
    : # already available
else
    apt-get install -y --no-install-recommends qt6-5compat-dev >/dev/null 2>&1 \
        && echo "INFO: installed qt6-5compat-dev for Qt6 build" \
        || echo "WARNING: failed to install qt6-5compat-dev; cmake configure may fail"
fi

# Configure project with unit tests and coverage instrumentation enabled
cmake -DCMAKE_SAFETYTEST_ARG="CMAKE_SAFETYTEST_ARG_ON" \
      -DDOTEST=ON \
      -DBUILD_TESTS=ON \
      -DCMAKE_BUILD_TYPE=Debug \
      "${projectdir}"

# Compile tests target
make -j"$(nproc)" test-deepin-reader

# DB 隔离: 重定向 Qt AppDataLocation,避免读写用户数据及跨运行状态残留
export XDG_DATA_HOME="${build_path}/ut-testdata"
rm -rf "${XDG_DATA_HOME}"
mkdir -p "${XDG_DATA_HOME}"

# Ensure report directory used by gtest exists inside the build tree
mkdir -p "${build_path}/report"

# Run tests and produce XML report
set +e
./tests/test-deepin-reader --gtest_output=xml:"${build_path}/report/report_deepin-reader.xml"
test_exit_code=$?
set -e

# Directory that holds coverage artifacts (build tree of the project)
workdir="${build_path}"

# Reset any stale coverage counters before recapture
# CI 镜像 lcov 为 2.x：对 gcov 计数器与源码不一致（inconsistent/mismatch）
# 直接报错中断，任一阶段失败都会导致覆盖率无法产出。
# 因此每一步 lcov/genhtml 都需要带上 --ignore-errors
# （lcov 1.x 不支持 --ignore-errors，保持原行为）。
LCOV_MAJOR=$(lcov --version 2>/dev/null | grep -oE '[0-9]+(\.[0-9]+)+' | head -1 | cut -d. -f1)
LCOV_IGN=""
if [ "${LCOV_MAJOR:-0}" -ge 2 ]; then
    LCOV_IGN="--ignore-errors inconsistent,mismatch,unused"
fi

lcov $LCOV_IGN --directory "${workdir}" --zerocounters || true

# Re-run tests so .gcda files reflect a clean run
# If the first run segfaulted, .gcda files won't exist (atexit not called on SIGSEGV).
# This re-run gives another chance; we also add a SIGSEGV handler as safety net.
rm -rf "${XDG_DATA_HOME}"
mkdir -p "${XDG_DATA_HOME}"
set +e
./tests/test-deepin-reader --gtest_output=xml:"${build_path}/report/report_deepin-reader.xml"
retest_exit_code=$?
set -e

# libdjvulibre21/deepin-pdfium 全局析构 bug: 进程退出阶段 free() 非法指针或段错误
# (SIGABRT=134 / SIGSEGV=139)，此时所有测试已通过且 XML 已写出。若 exit∈{134,139}
# 且 XML failures=0,则视为通过
is_exit_time_crash() {
    local code="$1"
    [ "$code" -eq 134 ] || [ "$code" -eq 139 ] || return 1
    local xml="${build_path}/report/report_deepin-reader.xml"
    [ -f "$xml" ] || return 1
    grep -q 'failures="0"' "$xml" 2>/dev/null
}

if is_exit_time_crash "$test_exit_code"; then
    echo "Note: first run exit $test_exit_code (third-party exit-time crash), but all tests passed — ignoring"
    test_exit_code=0
fi
if is_exit_time_crash "$retest_exit_code"; then
    echo "Note: re-run exit $retest_exit_code (third-party exit-time crash), but all tests passed — ignoring"
    retest_exit_code=0
fi

# Use the worst exit code between first and second run
test_exit_code=$((test_exit_code || retest_exit_code))

# Collect coverage data
lcov $LCOV_IGN -d "${workdir}" -c -o ./coverage.info

# Keep only reader/htmltopdf sources, drop tests themselves
lcov $LCOV_IGN --extract ./coverage.info '*/reader/*' '*/htmltopdf/*' -o ./coverage.info
lcov $LCOV_IGN --remove  ./coverage.info '*/tests/*' -o ./coverage.info

# Exclude compiler-generated and unreachable functions (D0Ev, Q_OBJECT tr, env-dependent lambdas)
python3 "${scriptdir}/exclude_unreachable.py" ./coverage.info ./coverage.info

# Generate HTML report
genhtml $LCOV_IGN -o ./html ./coverage.info

# Rename main index for downstream tooling
mv ./html/index.html ./html/cov_deepin-reader.html

# Publish artifacts into project report dir
# If report_path differs from build_path, copy; otherwise files are already in place
if [ "${report_path}" != "${build_path}" ]; then
    cp -r html  "${report_path}/"
    cp -r "${build_path}/report" "${report_path}/"
fi
cp -r asan*.log* "${report_path}/asan_deepin-reader.log" 2>/dev/null || true

# 生成摘要 JSON
echo "==> Generating summary JSON: ${report_path}/ut-summary.json"

python3 "${scriptdir}/gen-ut-summary.py"

exit $test_exit_code
