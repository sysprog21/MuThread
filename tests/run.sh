#!/bin/sh
# Run the functional tests: run.sh BUILD_DIR TEST...
# $RUN, if set, prefixes each command (e.g. "setarch x86_64 -R" for TSan).
# A test with a tests/NAME.expected file must also print exactly that.
dir=$1
shift
status=0
out=$(mktemp)
for t in "$@"; do
    $RUN "$dir/$t" > "$out"
    rc=$?
    cat "$out"
    if [ $rc -ne 0 ]; then
        echo "$t: FAILED (exit $rc)"
        status=1
    elif [ -f "tests/$t.expected" ]; then
        if cmp -s "$out" "tests/$t.expected"; then
            echo "$t: PASS"
        else
            echo "$t: FAIL (output differs from tests/$t.expected)"
            status=1
        fi
    fi
done
rm -f "$out"
exit $status
