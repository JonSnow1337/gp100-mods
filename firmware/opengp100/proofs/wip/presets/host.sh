#!/bin/bash
# host.sh TEST.c: the real sources with the sanitizers, and a test
W=$(cd "$(dirname "$0")" && pwd); P=$(realpath "$W/../.."); S=$(realpath "$P/../sources"); H=$P/.out/presets/wip/host; mkdir -p $H; T=$(realpath "$1"); cd $S
F="-std=gnu11 -g -O0 -fsanitize=address,undefined -ffunction-sections -fdata-sections -I. -Istorage -Iapp -Iboard -Iprotocol/midi -Iprotocol/midi/sysex -Iaudio/effects -Iaudio/effects/builder -Iaudio/effects/nam -Ibuild-host/generated -I$P/.out/presets/small"
xargs -a $W/host_sources.txt -P 3 -I{} bash -c 'o='$H'/$(echo {} | tr / _).o; [ $o -nt {} ] || gcc '"$F"' -w -c {} -o $o'
gcc $F -w $T $H/*.o -Wl,--gc-sections -Wl,--unresolved-symbols=ignore-all -lm -o $H/test && $H/test
