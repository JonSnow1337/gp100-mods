#!/bin/bash
# fuzz.sh [SECONDS]: damaged presets through the real code with address and undefined-behaviour checks, 4 at once (first time: a build of 2 minutes)
W=$(cd "$(dirname "$0")" && pwd); S=$W/../../../sources; B=$W/../../.out/presets/wip/san; mkdir -p "$B"
F="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all"
cmake -S "$S" -B "$B" -DBUILD_TESTING=OFF "-DCMAKE_C_FLAGS=$F" > "$B/log" 2>&1 && cmake --build "$B" -j 6 --target gp100_core >> "$B/log" 2>&1 || { tail -5 "$B/log"; exit 1; }
for t in fuzz_chain fuzz_import; do gcc -w $F -I"$S" -I"$S/storage" "$W/$t.c" "$(find "$B" -name libgp100_core.a)" -lm -o "$B/$t" || exit 1; done
for i in 1 2; do for t in fuzz_chain fuzz_import; do "$B/$t" $RANDOM "${1:-30}" 2>&1 | sed "s/^/$t: /" | head -20 & done; done; wait
