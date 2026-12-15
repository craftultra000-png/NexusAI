#!/bin/sh
# Unit tests (C) + system tests (real engine process against mock providers, needs python3).
set -e
cd "$(dirname "$0")/.."
make all test
python3 -m py_compile scripts/selenium_page_fetch.py tests/unit/test_selenium_proxy.py
python3 tests/unit/test_selenium_proxy.py
python3 tests/system/run_system_tests.py
