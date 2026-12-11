# -----------------------------
#  ゲーム本編(ステージ)の BGM を作る(自作の音。2026-12-11)。
#  依頼者「本編が暗い BGM でタイトルが明るめなので温度差が激しい」→ タイトル(tools/make_title_bgm.ps1)と
#  同じ明るい長調で、少し落ち着かせた曲。雲の上のステージに合う、ふわっとした感じ。
#  108BPM・ヘ長調・24 小節(約 53 秒)のループ。長く聞いても疲れないよう、音数を減らす:
#   ・アルペジオは 8分(タイトルは 16分)・鉄琴のような丸い音
#   ・メロディはやわらかく立ち上がる笛のような音
#   ・ドラムはキックとシェイカーを小さく、手拍子は B の所だけ
#  構成: 前奏 4 小節(F Am B♭ C)→ A 8 小節(同じ和音・メロディ)→ B 8 小節(Dm B♭ F C)→ 間奏 4 小節(F B♭ F C)→ 前奏へ。
#  波形の計算だけで作る(素材は使わない)。最後の音の余韻は先頭へ回して、つなぎ目が切れないようにする。
#  使い方: powershell -ExecutionPolicy Bypass -File tools\make_game_bgm.ps1
#  出力: assets\sound\bgm\bgm_game.wav (44.1kHz・16bit・ステレオ)
#  授業の課題のドキュメントでは、タイトルの曲と同じく「生成 AI(Claude)が書いた音を作るプログラムで作った自作の音」と書く。
# -----------------------------
param(
    [string]$Out = (Join-Path $PSScriptRoot "..\assets\sound\bgm\bgm_game.wav")
)

$code = @"
using System;
using System.IO;

public static class GameBgm
{
    const int Rate = 44100;
    const double Bpm = 108.0;
    const double Beat = 60.0 / Bpm;
    const int Bars = 24;
    static double Len = Bars * 4 * Beat;
    static int N = (int)(Len * Rate);
    static double[] L, R;
    static Random rng = new Random(2026);

    static double Freq(int midi) { return 440.0 * Math.Pow(2.0, (midi - 69) / 12.0); }

    // 音を足す(ループの長さを越えた分は先頭へ回す)。pan: -1 左 ～ +1 右
    static void Add(int i, double v, double pan)
    {
        int k = ((i % N) + N) % N;
        L[k] += v * Math.Sqrt(0.5 * (1.0 - pan));
        R[k] += v * Math.Sqrt(0.5 * (1.0 + pan));
    }

    // 鉄琴のような丸い音(サイン+少しの高い倍音・ゆっくり減る)。アルペジオ用。
    static void Bell(double t0, int midi, double amp, double pan)
    {
        double f = Freq(midi);
        int s = (int)(t0 * Rate), n = (int)(1.6 * Rate);
        for (int i = 0; i < n; i++) {
            double t = (double)i / Rate;
            double env = Math.Exp(-t * 3.2) * Math.Min(1.0, t * 300.0);
            double v = Math.Sin(2 * Math.PI * f * t)
                     + 0.25 * Math.Sin(2 * Math.PI * 4.0 * f * t) * Math.Exp(-t * 14.0)
                     + 0.10 * Math.Sin(2 * Math.PI * 2.0 * f * t) * Math.Exp(-t * 6.0);
            Add(s + i, v * env * amp, pan);
        }
    }

    // メロディ(笛のような音: サイン+少しの倍音・ゆっくり立ち上がる・やわらかいビブラート)。
    static void Flute(double t0, double dur, int midi, double amp)
    {
        double f = Freq(midi);
        int s = (int)(t0 * Rate), n = (int)((dur + 0.35) * Rate);
        double phase = 0;
        for (int i = 0; i < n; i++) {
            double t = (double)i / Rate;
            double vib = 1.0 + 0.005 * Math.Sin(2 * Math.PI * 5.0 * t) * Math.Min(1.0, Math.Max(0.0, t - 0.15) * 2.0);
            phase += f * vib / Rate;
            double v = Math.Sin(2 * Math.PI * phase) + 0.18 * Math.Sin(2 * Math.PI * phase * 2) + 0.06 * Math.Sin(2 * Math.PI * phase * 3)
                     + 0.015 * (rng.NextDouble() * 2 - 1);   // 息の音を少し
            double env = Math.Min(1.0, t / 0.04) * (t < dur ? (1.0 - 0.15 * t / Math.Max(dur, 0.01)) : 0.85 * Math.Exp(-(t - dur) * 10.0));
            Add(s + i, v * env * amp, -0.05);
        }
    }

    // ベース(丸いサイン中心・4分音符)。
    static void Bass(double t0, double dur, int midi, double amp)
    {
        double f = Freq(midi);
        int s = (int)(t0 * Rate), n = (int)((dur + 0.06) * Rate);
        for (int i = 0; i < n; i++) {
            double t = (double)i / Rate;
            double v = Math.Sin(2 * Math.PI * f * t) + 0.25 * Math.Sin(2 * Math.PI * 2 * f * t);
            double env = Math.Min(1.0, t * 250.0) * Math.Exp(-t * 1.8) * (t < dur ? 1.0 : Math.Exp(-(t - dur) * 50.0));
            Add(s + i, v * env * amp, 0.0);
        }
    }

    // パッド(少しずらした2本ののこぎり波を重ねて、強くこもらせる。ゆっくり立ち上がる)。
    static void Pad(double t0, double dur, int[] chord, double amp)
    {
        int s = (int)(t0 * Rate), n = (int)((dur + 0.6) * Rate);
        foreach (int m in chord) {
            double f = Freq(m);
            double y1 = 0, y2 = 0;
            for (int i = 0; i < n; i++) {
                double t = (double)i / Rate;
                double a = (f * 1.004 * t) % 1.0, b = (f * 0.996 * t) % 1.0;
                double saw = (2 * a - 1) + (2 * b - 1);
                y1 += (saw - y1) * 0.04; y2 += (y1 - y2) * 0.04;
                double env = Math.Min(1.0, t / 0.6) * (t < dur ? 1.0 : Math.Exp(-(t - dur) * 5.0));
                Add(s + i, y2 * env * amp, (m % 2 == 0) ? -0.4 : 0.4);
            }
        }
    }

    static void Kick(double t0, double amp)
    {
        int s = (int)(t0 * Rate), n = (int)(0.3 * Rate);
        double phase = 0;
        for (int i = 0; i < n; i++) {
            double t = (double)i / Rate;
            double f = 48 + 80 * Math.Exp(-t * 30.0);
            phase += f / Rate;
            Add(s + i, Math.Sin(2 * Math.PI * phase) * Math.Exp(-t * 11.0) * amp, 0.0);
        }
    }

    static void Clap(double t0, double amp)
    {
        int s = (int)(t0 * Rate), n = (int)(0.2 * Rate);
        double y = 0;
        for (int i = 0; i < n; i++) {
            double t = (double)i / Rate;
            double noise = rng.NextDouble() * 2 - 1;
            double hp = noise - y; y += (noise - y) * 0.3;
            double env = Math.Exp(-t * 26.0);
            Add(s + i, hp * env * amp, -0.15);
        }
    }

    // シェイカー(短い高いノイズ)。
    static void Shaker(double t0, double amp, double pan)
    {
        int s = (int)(t0 * Rate), n = (int)(0.08 * Rate);
        double y = 0;
        for (int i = 0; i < n; i++) {
            double t = (double)i / Rate;
            double noise = rng.NextDouble() * 2 - 1;
            double hp = noise - y; y += (noise - y) * 0.7;
            double env = Math.Min(1.0, t * 400.0) * Math.Exp(-t * 45.0);
            Add(s + i, hp * env * amp, pan);
        }
    }

    // 8分音符のメロディを鳴らす(-1 休み・0 前の音を伸ばす)。
    static void PlayMelody(double t0, int[] mel, double amp, int shift)
    {
        for (int e = 0; e < 8; e++) {
            if (mel[e] <= 0) continue;
            int len = 1;
            while (e + len < 8 && mel[e + len] == 0) len++;
            Flute(t0 + e * Beat / 2, len * Beat / 2 * 0.95, mel[e] + shift, amp);
        }
    }

    public static void Make(string path)
    {
        L = new double[N]; R = new double[N];

        // 和音(ヘ長調)。
        int[] F = { 53, 57, 60, 65 }, Am = { 52, 57, 60, 64 }, Bb = { 53, 58, 62, 65 }, C = { 52, 55, 60, 67 }, Dm = { 53, 57, 62, 65 };
        int[][] chordsA = { F, Am, Bb, C };
        int[][] chordsB = { Dm, Bb, F, C };
        int[][] chordsE = { F, Bb, F, C };
        int[] rootsA = { 41, 45, 46, 48 }, rootsB = { 38, 46, 41, 48 }, rootsE = { 41, 46, 41, 48 };

        // メロディ。
        int[][] melA1 = {
            new[] { 72, 0, 69, 0, 65, 67, 69, 0 }, new[] { 72, 0, 76, 0, 74, 0, 72, -1 },
            new[] { 74, 0, 70, 0, 74, 77, 76, 74 }, new[] { 72, 0, 0, 0, 67, 0, -1, -1 } };
        int[][] melA2 = {
            new[] { 72, 0, 69, 0, 65, 67, 69, 72 }, new[] { 76, 0, 77, 76, 74, 0, 72, -1 },
            new[] { 74, 0, 77, 0, 79, 0, 77, 76 }, new[] { 79, 0, 76, 0, 72, 0, -1, -1 } };
        int[][] melB1 = {
            new[] { 74, 0, 0, 77, 0, 0, 81, 0 }, new[] { 79, 0, 77, 0, 74, 0, -1, -1 },
            new[] { 77, 0, 76, 0, 77, 0, 81, 0 }, new[] { 79, 0, 0, 0, -1, -1, -1, -1 } };
        int[][] melB2 = {
            new[] { 74, 0, 0, 77, 0, 0, 81, 0 }, new[] { 82, 0, 81, 0, 79, 0, 77, 0 },
            new[] { 76, 0, 77, 0, 81, 0, 79, 77 }, new[] { 76, 0, 0, 0, 72, 0, -1, -1 } };
        // 間奏は1オクターブ下で短く答える。
        int[][] melE = {
            new[] { 69, 0, 72, 0, -1, -1, -1, -1 }, new[] { 70, 0, 74, 0, -1, -1, -1, -1 },
            new[] { 72, 0, 69, 0, 65, 0, -1, -1 }, new[] { 67, 0, 0, 0, -1, -1, -1, -1 } };

        int[] arp = { 0, 1, 2, 3, 2, 3, 1, 2 };   // 8分のアルペジオの順

        for (int bar = 0; bar < Bars; bar++) {
            double t0 = bar * 4 * Beat;
            int c = bar % 4;
            int section = bar / 4;   // 0 前奏, 1-2 A, 3-4 B, 5 間奏
            int[][] chords = (section == 3 || section == 4) ? chordsB : (section == 5 ? chordsE : chordsA);
            int[] roots = (section == 3 || section == 4) ? rootsB : (section == 5 ? rootsE : rootsA);

            Pad(t0, 4 * Beat, chords[c], 0.045);

            // アルペジオ(8分)。
            for (int e = 0; e < 8; e++) {
                int m = chords[c][arp[e]] + 12;
                Bell(t0 + e * Beat / 2, m, (e % 2 == 0) ? 0.075 : 0.055, (e % 2 == 0) ? -0.5 : 0.5);
            }

            // ベース(4分。根音・根音・5度・根音)。前奏の1小節目はお休み。
            if (bar >= 1) {
                int[] bassPat = { 0, 0, 7, 0 };
                for (int b = 0; b < 4; b++) Bass(t0 + b * Beat, Beat * 0.85, roots[c] + bassPat[b], 0.20);
            }

            // ドラム(前奏の3小節目から)。キックは1・3拍、シェイカーは8分、手拍子は B だけ2・4拍。
            if (bar >= 2) {
                Kick(t0, 0.42); Kick(t0 + 2 * Beat, 0.36);
                for (int e = 0; e < 8; e++) Shaker(t0 + e * Beat / 2, (e % 2 == 1) ? 0.05 : 0.03, 0.35);
                if (section == 3 || section == 4) { Clap(t0 + Beat, 0.08); Clap(t0 + 3 * Beat, 0.08); }
                if (c == 3 && section != 5) Kick(t0 + 3.5 * Beat, 0.28);
            }

            // メロディ。
            int[] mel = null;
            if (section == 1) mel = melA1[c];
            else if (section == 2) mel = melA2[c];
            else if (section == 3) mel = melB1[c];
            else if (section == 4) mel = melB2[c];
            else if (section == 5) mel = melE[c];
            if (mel != null) PlayMelody(t0, mel, (section == 5) ? 0.08 : 0.10, 0);
        }

        // 大きさ: 遊んでいる間は効果音と重なるので、タイトルの曲(約 -21 LUFS)より少し小さい約 -22.5 LUFS にする(一番大きい所を 0.37 に)。
        double peak = 0;
        for (int i = 0; i < N; i++) peak = Math.Max(peak, Math.Max(Math.Abs(L[i]), Math.Abs(R[i])));
        double gain = 0.37 / Math.Max(peak, 1e-6);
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
[GameBgm]::Make($full)
Write-Output "wrote $full"
