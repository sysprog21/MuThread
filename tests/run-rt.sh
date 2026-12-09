#!/bin/sh
# Run the real-time tests on one CPU with root privilege:
#   run-rt.sh BUILD_DIR CPU [RUNS]
# The priority-inversion test runs RUNS times per protocol (default 20); the
# plain mutex must show inversion every time, the others never. Any other
# exit status, including a crash or a time-out, is a failure.
dir=$1
cpu=$2
runs=${3:-20}
status=0
run() { sudo timeout 30 taskset -c "$cpu" $RUN "$@"; }

for proto in none inherit protect; do
    inverted=0
    for i in $(seq "$runs"); do
        out=$(run "$dir/test-prio-inversion" "$proto")
        rc=$?
        case $rc in
        0) ;;
        1) inverted=$((inverted + 1)) ;;
        77) echo "$out"; exit 0 ;;
        *) echo "test-prio-inversion $proto: exit $rc"; status=1 ;;
        esac
    done
    echo "test-prio-inversion $proto: inversion in $inverted of $runs runs"
    if [ "$proto" = none ]; then
        [ $inverted -eq "$runs" ] || status=1
    else
        [ $inverted -eq 0 ] || status=1
    fi
done
run "$dir/test-pp-restore" || status=1
run "$dir/test-prio-wake" || status=1
exit $status
