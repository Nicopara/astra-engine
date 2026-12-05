using System;
using System.IO;
using System.Text;

namespace Astra.Dsp;

public static class AstraWavExporter
{
    public static void WritePcm16Wav(string filePath, ReadOnlySpan<short> pcm16, int sampleRate, short channels)
    {
        string dir = Path.GetDirectoryName(filePath);
        if (!string.IsNullOrEmpty(dir))
            Directory.CreateDirectory(dir);

        int dataBytes = pcm16.Length * sizeof(short);
        int byteRate = sampleRate * channels * sizeof(short);
        short blockAlign = (short)(channels * sizeof(short));

        using var fs = new FileStream(filePath, FileMode.Create, FileAccess.Write, FileShare.None);
        using var bw = new BinaryWriter(fs, Encoding.ASCII);

        bw.Write(Encoding.ASCII.GetBytes("RIFF"));
        bw.Write(36 + dataBytes);
        bw.Write(Encoding.ASCII.GetBytes("WAVE"));
        bw.Write(Encoding.ASCII.GetBytes("fmt "));
        bw.Write(16);
        bw.Write((short)1);
        bw.Write(channels);
        bw.Write(sampleRate);
        bw.Write(byteRate);
        bw.Write(blockAlign);
        bw.Write((short)16);
        bw.Write(Encoding.ASCII.GetBytes("data"));
        bw.Write(dataBytes);

        for (int i = 0; i < pcm16.Length; i++)
            bw.Write(pcm16[i]);
    }
}
