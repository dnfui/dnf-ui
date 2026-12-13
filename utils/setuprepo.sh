#!/bin/sh
# SPDX-License-Identifier: MIT
BASE_PATH=$(git rev-parse --show-toplevel)
git config core.hooksPath "$BASE_PATH/hooks"
