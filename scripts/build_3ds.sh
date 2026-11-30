#!/usr/bin/env bash
set -euo pipefail
docker run --rm -u "$(id -u):$(id -g)" -v "$(pwd):/workspace" -w /workspace devkitpro/devkitarm:latest make "$@"
