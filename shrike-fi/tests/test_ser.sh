#!/bin/bash
# Host test: fi_load.py against ser_core.c (pty simulator), clean + with dropped/corrupted chunks. No board.
set -e
cd "$(dirname "$0")"
gcc -Wall -Wextra -O1 -fsanitize=address,undefined -o /tmp/ser_sim_$$ ser_sim.c ../src/ser_core.c
head -c 46408 /dev/urandom > /tmp/img_$$.bin
for mode in "" "--drop 7" "--flip 5"; do
  /tmp/ser_sim_$$ $mode > /tmp/pty_$$ 2>/tmp/sim_$$.log & SP=$!
  sleep 0.3; PTY=$(cat /tmp/pty_$$)
  echo "== mode '$mode' on $PTY"
  F=../tools/fi_load.py
  python3 $F -p $PTY ping
  python3 $F -p $PTY info
  python3 $F -p $PTY load /tmp/img_$$.bin
  python3 $F -p $PTY --baud 921600 store /tmp/img_$$.bin
  python3 $F -p $PTY info | grep -q "store: valid"
  python3 $F -p $PTY boot
  python3 $F -p $PTY erase
  python3 $F -p $PTY info | grep -q "store: empty"
  python3 $F -p $PTY boot && { echo "boot after erase should fail"; kill $SP; exit 1; } || true
  grep -c "configure crc" /tmp/sim_$$.log
  kill $SP; wait $SP 2>/dev/null || true
done
echo ALL TESTS PASSED
rm -f /tmp/ser_sim_$$ /tmp/img_$$.bin /tmp/pty_$$ /tmp/sim_$$.log
