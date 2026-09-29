#!/bin/bash
# csv2clip.sh <offsets.csv> <出力 clip> <クリップ名> <コマの間隔> <最後のコマ> <duration> [コメント]
csv=$1; out=$2; name=$3; step=$4; last=$5; dur=$6; note=$7
awk -F, -v step="$step" -v last="$last" -v dur="$dur" -v name="$name" -v note="$note" '
NR==1 { for (i = 2; i <= NF; i++) h[i] = $i; nf = NF; next }
{ f = $1 + 0; if ((f - 1) % step == 0 || f == last) { n++; fr[n] = f; for (i = 2; i <= nf; i++) v[n, i] = $i + 0 } }
END {
  printf "# TPSBuildAction custom animation clip v1\r\n"
  if (note != "") printf "# %s\r\n", note
  printf "CLIP name=%s fps=30 duration=%s loop=0 blend=Additive fadeIn=0.05 fadeOut=0.1\r\n", name, dur
  for (i = 2; i <= nf; i++) {
    mn = 1e9; mx = -1e9
    for (k = 1; k <= n; k++) { if (v[k, i] < mn) mn = v[k, i]; if (v[k, i] > mx) mx = v[k, i] }
    if (mx - mn < 1.5 && (mx < 1.5 && mn > -1.5)) continue
    split(h[i], bc, ".")
    for (k = 1; k <= n; k++) {
      t = (fr[k] - 1) / (last - 1) * dur
      tg = (k == 1 || k == n) ? "Flat" : "Auto"
      printf "KEY bone=mixamorig:%s ch=%s t=%.3g v=%.1f in=0 out=0 interp=Hermite tangent=%s\r\n", bc[1], bc[2], t, v[k, i], tg
    }
  }
}' "$csv" > "$out"
