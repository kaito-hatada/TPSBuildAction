#!/bin/bash
# rampcut.sh <in.csv> <out.csv> <最後のコマ>  : 1〜最後のコマだけ残し、最後のコマの値が 0 になるよう線形に引く（1コマ目はそのまま）
awk -F, -v last="$3" 'BEGIN{OFS=","} NR==1{print; next} {f=$1+0; if (f<=last) { n++; for(i=1;i<=NF;i++) v[n,i]=$i; nf=NF; fr[n]=f } }
END { for (k=1;k<=n;k++) { w=(fr[k]-1)/(last-1); line=fr[k]; for (i=2;i<=nf;i++) line=line "," sprintf("%.1f", v[k,i]-v[n,i]*w); print line } }' "$1" > "$2"
