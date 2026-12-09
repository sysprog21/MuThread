#!/bin/sh
# Run the functional tests: run.sh BUILD_DIR TEST...
# $RUN, if set, prefixes each command (e.g. "setarch x86_64 -R" for TSan).
dir=$1
shift
status=0
for t in "$@"; do
    $RUN "$dir/$t"
    rc=$?
    if [ $rc -ne 0 ]; then
        echo "$t: FAILED (exit $rc)"
        status=1
    fi
done
exit $status
