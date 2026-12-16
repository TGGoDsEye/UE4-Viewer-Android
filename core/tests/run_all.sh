#!/bin/sh
# usage: tests/run_all.sh <build/uecore_cli> <unpack folder> <app_blueprint/golden>
set -e
python3 "$(dirname "$0")/run_golden.py" "$@"
python3 "$(dirname "$0")/glb_compare.py" "$@"
python3 "$(dirname "$0")/model_compare.py" "$@"
python3 "$(dirname "$0")/anim_compare.py" "$@"
python3 "$(dirname "$0")/times_compare.py" "$@"
