#!/bin/bash
B=/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo
BIN=$1
for n in 20000 200000; do
  for d in 2 3; do
    $B/cpp/fc_gen $n $d 42 t > $B/.scratch/bb.csv
    $BIN $B/.scratch/bb.csv $d $B/.scratch/bb_out.txt 2>&1 | tail -1 | sed "s/^/n=$n d=$d /"
  done
done
