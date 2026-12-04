# -----------------------------
#  タイトル画面の BGM を作る(自作の音。2026-12-04)。
#  依頼者「今のくらーい雰囲気の BGM より新しいのが欲しい」→ 明るく弾む 120BPM・ハ長調の 32 秒のループ。
#  和音は C → G → Am → F のくり返し。パッド・ベース・アルペジオ(16分)・メロディ・ドラムを、
#  波形の計算だけで作る(素材は使わない)。最後の音の余韻は先頭へ回して、つなぎ目が切れないようにする。
#  使い方: powershell -ExecutionPolicy Bypass -File tools\make_title_bgm.ps1
#  出力: assets\sound\bgm\bgm_title.wav (44.1kHz・16bit・ステレオ)
#  授業の課題 No.08 のドキュメントでは「生成 AI(Claude)が書いた音を作るプログラムで作った自作の音」と書く。
# -----------------------------
param(
    [string]$Out = (Join-Path $PSScriptRoot "..\assets\sound\bgm\bgm_title.wav")
)

$code = @"
using System;
using System.IO;
using System.Collections.Generic;

public static class TitleBgm
{
    const int Rate = 44100;
    const double Bpm = 120.0;
    const double Beat = 60.0 / Bpm;          // 0.5 秒
    const int Bars = 16;
    static double Len = Bars * 4 * Beat;      // 32 秒
    static int N = (int)(Len * Rate);
    static double[] L, R;
    static Random rng = new Random(12345);

    static double Freq(int midi) { return 440.0 * Math.Pow(2.0, (midi - 69) / 12.0); }

    // 音を足す(ループの長さを越えた分は先頭へ回す)。pan: -1 左 〜 +1 右
    static void Add(int i, double v, double pan)
    {
        int k = ((i % N) + N) % N;
        L[k] += v * Math.Sqrt(0.5 * (1.0 - pan));
        R[k] += v * Math.Sqrt(0.5 * (1.0 + pan));
    }

    // 弦をはじいたような音(サイン+倍音・速く減る)。アルペジオ用。
    static void Pluck(double t0, double dur, int midi, double amp, double pan)
    {
        double f = Freq(midi);
        int s = (int)(t0 * Rate), n = (int)((dur + 0.6) * Rate);
        for (int i = 0; i < n; i++) {
            double t = (double)i / Rate;
            double env = Math.Exp(-t * 7.0) * Math.Min(1.0, t * 400.0);
            double v = Math.Sin(2 * Math.PI * f * t) + 0.35 * Math.Sin(2 * Math.PI * 2 * f * t) * Math.Exp(-t * 12.0)
                     + 0.15 * Math.Sin(2 * Math.PI * 3 * f * t) * Math.Exp(-t * 18.0);
            Add(s + i, v * env * amp, pan);
        }
    }

    // メロディ(三角波・少しビブラート・やわらかく立ち上がる)。
    static void Lead(double t0, double dur, int midi, double amp)
    {
        double f = Freq(midi);
        int s = (int)(t0 * Rate), n = (int)((dur + 0.25) * Rate);
        double phase = 0;
        for (int i = 0; i < n; i++) {
            double t = (double)i / Rate;
            double vib = 1.0 + 0.004 * Math.Sin(2 * Math.PI * 5.5 * t) * Math.Min(1.0, t * 3.0);
            phase += f * vib / Rate;
            double tri = 2.0 * Math.Abs(2.0 * (phase - Math.Floor(phase + 0.5))) - 1.0;
            double env = Math.Min(1.0, t * 60.0) * (t < dur ? (1.0 - 0.25 * t / Math.Max(dur, 0.01)) : 0.75 * Math.Exp(-(t - dur) * 14.0));
            double v = tri * 0.8 + 0.2 * Math.Sin(2 * Math.PI * phase * 2);
            Add(s + i, v * env * amp, 0.05);
        }
    }

    // ベース(丸い矩形波を少しこもらせる)。
    static void Bass(double t0, double dur, int midi, double amp)
    {
        double f = Freq(midi);
        int s = (int)(t0 * Rate), n = (int)((dur + 0.05) * Rate);
        double y = 0;
        for (int i = 0; i < n; i++) {
            double t = (double)i / Rate;
            double sq = Math.Sin(2 * Math.PI * f * t) + 0.3 * Math.Sin(2 * Math.PI * 3 * f * t) / 3.0 + 0.5 * Math.Sin(2 * Math.PI * 2 * f * t) * 0.3;
            double env = Math.Min(1.0, t * 300.0) * Math.Exp(-t * 3.0) * (t < dur ? 1.0 : Math.Exp(-(t - dur) * 60.0));
            y += (sq - y) * 0.35;
            Add(s + i, y * env * amp, 0.0);
        }
    }

    // パッド(少しずらした2本ののこぎり波を重ねて、こもらせる。ゆっくり立ち上がる)。
    static void Pad(double t0, double dur, int[] chord, double amp)
    {
        int s = (int)(t0 * Rate), n = (int)((dur + 0.4) * Rate);
        foreach (int m in chord) {
            double f = Freq(m);
            double y1 = 0, y2 = 0;
            for (int i = 0; i < n; i++) {
                double t = (double)i / Rate;
                double a = (f * 1.003 * t) % 1.0, b = (f * 0.997 * t) % 1.0;
                double saw = (2 * a - 1) + (2 * b - 1);
                y1 += (saw - y1) * 0.06; y2 += (y1 - y2) * 0.06;
                double env = Math.Min(1.0, t / 0.35) * (t < dur ? 1.0 : Math.Exp(-(t - dur) * 8.0));
                Add(s + i, y2 * env * amp, (m % 2 == 0) ? -0.35 : 0.35);
            }
        }
    }

    static void Kick(double t0, double amp)
    {
        int s = (int)(t0 * Rate), n = (int)(0.35 * Rate);
        double phase = 0;
        for (int i = 0; i < n; i++) {
            double t = (double)i / Rate;
            double f = 45 + 110 * Math.Exp(-t * 35.0);
            phase += f / Rate;
            Add(s + i, Math.Sin(2 * Math.PI * phase) * Math.Exp(-t * 9.0) * amp, 0.0);
        }
    }

    static void Clap(double t0, double amp)
    {
        int s = (int)(t0 * Rate), n = (int)(0.25 * Rate);
        double y = 0;
        for (int i = 0; i < n; i++) {
            double t = (double)i / Rate;
            double noise = rng.NextDouble() * 2 - 1;
            double hp = noise - y; y += (noise - y) * 0.25;   // 低い音を少し削る
            double env = Math.Exp(-t * 22.0) * (1.0 + 0.6 * Math.Exp(-t * 200.0));
            Add(s + i, hp * env * amp, 0.1);
        }
    }

    static void Hat(double t0, double amp, double pan)
    {
        int s = (int)(t0 * Rate), n = (int)(0.06 * Rate);
        double y = 0;
        for (int i = 0; i < n; i++) {
            double t = (double)i / Rate;
            double noise = rng.NextDouble() * 2 - 1;
            double hp = noise - y; y += (noise - y) * 0.6;
            Add(s + i, hp * Math.Exp(-t * 70.0) * amp, pan);
        }
    }

    public static void Make(string path)
    {
        L = new double[N]; R = new double[N];
        // 和音(C → G → Am → F)。
        int[][] chords = {
            new[] { 60, 64, 67, 72 }, new[] { 59, 62, 67, 71 }, new[] { 57, 60, 64, 69 }, new[] { 57, 60, 65, 69 } };
        int[] roots = { 36, 43, 45, 41 };
        // メロディ(8分音符。-1 休み・0 前の音を伸ばす)。
        int[][] melA = {
            new[] { 76, 79, 84, 79, 76, -1, 74, 76 }, new[] { 74, 79, 83, 79, 74, -1, 72, 74 },
            new[] { 72, 76, 81, 76, 72, -1, 71, 72 }, new[] { 69, 72, 77, 81, 79, 0, 0, -1 } };
        int[][] melB = {
            new[] { 79, 0, 0, 76, 84, 0, 0, -1 }, new[] { 83, 0, 0, 79, 86, 0, 0, -1 },
            new[] { 84, 0, 0, 81, 76, 0, 79, 0 }, new[] { 77, 0, 81, 0, 79, 0, 0, -1 } };
        int[][] melEnd = {
            melA[0], melA[1], melA[2], new[] { 69, 72, 77, 81, 79, -1, 76, 74 } };

        for (int bar = 0; bar < Bars; bar++) {
            double t0 = bar * 4 * Beat;
            int c = bar % 4;
            Pad(t0, 4 * Beat, chords[c], 0.05);
            // ベース: 8分で根音とオクターブ。
            for (int e = 0; e < 8; e++) {
                int m = roots[c] + ((e % 2 == 1) ? 12 : 0);
                Bass(t0 + e * Beat / 2, Beat / 2 * 0.8, m, (bar < 2) ? 0.0 : 0.20);
            }
            // アルペジオ: 16分で和音を上下に。
            int[] order = { 0, 1, 2, 3, 2, 1, 2, 3 };
            for (int s16 = 0; s16 < 16; s16++) {
                int m = chords[c][order[s16 % 8]] + 12;
                Pluck(t0 + s16 * Beat / 4, Beat / 4, m, 0.07, (s16 % 2 == 0) ? -0.45 : 0.45);
            }
            // ドラム(3小節目から)。
            if (bar >= 2) {
                for (int b = 0; b < 4; b++) {
                    if (b == 0 || b == 2) Kick(t0 + b * Beat, 0.55);
                    if (b == 1 || b == 3) Clap(t0 + b * Beat, 0.16);
                    Hat(t0 + b * Beat + Beat / 2, 0.07, 0.3);
                }
                if (c == 3) Kick(t0 + 3.5 * Beat, 0.4);
            }
            // メロディ(5小節目から)。
            int[] mel = null;
            if (bar >= 4 && bar < 8) mel = melA[c];
            else if (bar >= 8 && bar < 12) mel = melB[c];
            else if (bar >= 12) mel = melEnd[c];
            if (mel != null) {
                for (int e = 0; e < 8; e++) {
                    if (mel[e] <= 0) continue;
                    int len = 1;
                    while (e + len < 8 && mel[e + len] == 0) len++;
                    Lead(t0 + e * Beat / 2, len * Beat / 2 * 0.92, mel[e], 0.11);
                }
            }
        }

        // 大きさをそろえる(一番大きい所を -7dB 程度に)。やわらかく頭を抑える。
        double peak = 0;
        for (int i = 0; i < N; i++) peak = Math.Max(peak, Math.Max(Math.Abs(L[i]), Math.Abs(R[i])));
        double gain = 0.45 / Math.Max(peak, 1e-6);   // 今までの BGM と同じぐらいの大きさ
        using (var fs = new FileStream(path, FileMode.Create))
        using (var w = new BinaryWriter(fs)) {
            int dataBytes = N * 2 * 2;
            w.Write(new[] { 'R', 'I', 'F', 'F' }); w.Write(36 + dataBytes);
            w.Write(new[] { 'W', 'A', 'V', 'E' }); w.Write(new[] { 'f', 'm', 't', ' ' });
            w.Write(16); w.Write((short)1); w.Write((short)2); w.Write(Rate); w.Write(Rate * 4); w.Write((short)4); w.Write((short)16);
            w.Write(new[] { 'd', 'a', 't', 'a' }); w.Write(dataBytes);
            for (int i = 0; i < N; i++) {
                w.Write((short)(Math.Tanh(L[i] * gain * 1.2) / 1.2 * 32000));
                w.Write((short)(Math.Tanh(R[i] * gain * 1.2) / 1.2 * 32000));
            }
        }
    }
}
"@

Add-Type -TypeDefinition $code -Language CSharp
$full = [System.IO.Path]::GetFullPath($Out)
[TitleBgm]::Make($full)
Write-Output "wrote $full"
