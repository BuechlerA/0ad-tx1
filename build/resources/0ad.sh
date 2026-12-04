#!/bin/sh

# tx1-mainline: NVIDIA's OpenGL driver on L4T does its own work on a thread of its own, off the game's main
# thread (on a Jetson TX1: 42 to 53 fps in the same match).
export __GL_THREADED_OPTIMIZATIONS=1

pyrogenesis=$(which pyrogenesis 2> /dev/null)
if [ -x "$pyrogenesis" ] ; then
  "$pyrogenesis" "$@"
elif [ -x /usr/games/pyrogenesis ] ; then
  # Fallback in case /usr/games is not in $PATH; see #679033 and LP: #1380737
  /usr/games/pyrogenesis "$@"
else
  echo "Error: pyrogenesis not found in ($PATH)"
  exit 1
fi
