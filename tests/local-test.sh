#!/bin/bash

# SPDX-FileCopyrightText: 2023-2026 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later

#workdir=$(cd ../../$(dirname $0)/build-filemanager-unknown-Debug/test; pwd)

workdir=.

executable=test-deepin-reader

build_dir=$workdir

result_coverage_dir=$build_dir/coverage

result_report_dir=$build_dir/report/report.xml

#下面二选1进行操作，一种正向操作，一种逆向操作

extract_info="*/deepin-reader/*"

remove_info="*/tests/*"

$build_dir/$executable --gtest_output=xml:$result_report_dir

# CI 镜像 lcov 为 2.x：对 gcov 计数器与源码不一致（inconsistent/mismatch）
# 直接报错中断，任一阶段失败都会导致覆盖率无法产出。
# 因此每一步 lcov/genhtml 都需要带上 --ignore-errors
# （lcov 1.x 不支持 --ignore-errors，保持原行为）。
LCOV_MAJOR=$(lcov --version 2>/dev/null | grep -oE '[0-9]+(\.[0-9]+)+' | head -1 | cut -d. -f1)
LCOV_IGN=""
if [ "${LCOV_MAJOR:-0}" -ge 2 ]; then
    LCOV_IGN="--ignore-errors inconsistent,mismatch,unused"
fi

lcov $LCOV_IGN -d $build_dir -c -o $build_dir/coverage.info

lcov $LCOV_IGN --remove $build_dir/coverage.info $remove_info --output-file $build_dir/coverage.info

lcov $LCOV_IGN --extract $build_dir/coverage.info $extract_info --output-file  $build_dir/coverage.info

lcov $LCOV_IGN --list-full-path -e $build_dir/coverage.info -o $build_dir/coverage-stripped.info

genhtml $LCOV_IGN -o $result_coverage_dir $build_dir/coverage.info

nohup x-www-browser $result_coverage_dir/index.html &

nohup x-www-browser $result_report_dir &

lcov $LCOV_IGN -d $build_dir -z

exit 0
