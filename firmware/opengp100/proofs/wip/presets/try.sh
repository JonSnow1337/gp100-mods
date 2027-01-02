#!/bin/bash
# try.sh TEXT...: run the proofs with these names one after the other in the background; return when done or after 50 s
cd "$(dirname "$0")/../.."
T=.out/presets/wip; mkdir -p $T
( flock 9; : > $T/now.log; for t in "$@"; do timeout 170 python3 cbmc/presets.py ${SAB:---no-sabotage} --only "$t" 2>&1 | grep --line-buffered -v "^[12]\. \|^PASSED\|^$" >> $T/now.log; done; echo DONE >> $T/now.log ) 9>$T/lock >/dev/null 2>&1 &
sleep 0.3; for i in $(seq 30); do grep -q DONE $T/now.log 2>/dev/null && break; sleep 0.5; done; cat $T/now.log
