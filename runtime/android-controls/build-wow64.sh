#!/bin/bash
set -euo pipefail
recipe=$(cd "$(dirname "$0")" && pwd)
exec cargo run --quiet --locked --offline --manifest-path "$recipe/../../core/Cargo.toml" --bin build_wow64 -- \
    "${1:?source directory required}" "${2:?build directory required}" "$recipe"
