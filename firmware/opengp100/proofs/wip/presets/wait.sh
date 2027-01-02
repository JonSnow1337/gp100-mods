#!/bin/bash
# wait.sh N: until N more results are there or all is done, at most 25 s; then only the new lines
cd "$(dirname "$0")/../.."; L=.out/presets/wip/now.log; P=.out/presets/wip/seen; had=$(cat $P 2>/dev/null || echo 0); [ $had -gt $(wc -l < $L) ] && had=0
start=$(grep -c "^  ok\|^  FAIL" $L); for i in $(seq 50); do grep -q DONE $L && break; [ $(( $(grep -c "^  ok\|^  FAIL" $L) - start )) -ge ${1:-3} ] && break; sleep 0.5; done
tail -n +$((had+1)) $L | cut -c1-230; wc -l < $L > $P
