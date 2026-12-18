#!/bin/zsh
export D=/tmp/claude-1000/-home-kraibse-clones-Eglantine/04a8eba2-8305-4b0f-95cb-81edb1d67030/scratchpad/ootlab
C=~/.cache/eglantine/shader/0400486024dec000
cd /home/kraibse/clones/Eglantine
L=(python3 -I tools/nx2/lab_ctl.py -d "$D")
for tag in m1b; do
  rm -f $C/vulkan*.mythos.bin $C/warm-compute.done
  .claude/skills/nx2-lab-automation/scripts/to_gameplay.sh --binary /tmp/claude-1000/-home-kraibse-clones-Eglantine/04a8eba2-8305-4b0f-95cb-81edb1d67030/scratchpad/eden-cli-$tag
  for dir in up left down right up right down left; do $L press $dir --hold 6000; done
  $L capture --settle 2 --out $D/after-walk-$tag.png
  $L stop
  sleep 3
  cp $D/emulator.log /tmp/claude-1000/-home-kraibse-clones-Eglantine/04a8eba2-8305-4b0f-95cb-81edb1d67030/scratchpad/lab-$tag.log
done
