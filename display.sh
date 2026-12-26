# On XQuartz, automatic -displayfd allocation can reuse the parent socket.
# Ask for an unused number explicitly and still wait for the readiness fd.
number=100
while [ -e "/tmp/.X11-unix/X$number" ] || [ -e "/tmp/.X$number-lock" ] ||
      [ "${DISPLAY:-}" = ":$number" ]; do
    number=$((number+1))
done
