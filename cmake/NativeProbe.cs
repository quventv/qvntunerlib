using System;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using Microsoft.Win32.SafeHandles;

/// <summary>Runs one bounded native metadata probe and owns its descendants.</summary>
public static class QvnNativeProbe
{
    private const int ExtendedLimitInformation = 9;
    private const uint KillOnJobClose = 0x2000;
    private const int SignalKill = 9;

    [StructLayout(LayoutKind.Sequential)]
    private struct BasicLimits
    {
        public long PerProcessUserTimeLimit;
        public long PerJobUserTimeLimit;
        public uint LimitFlags;
        public UIntPtr MinimumWorkingSetSize;
        public UIntPtr MaximumWorkingSetSize;
        public uint ActiveProcessLimit;
        public UIntPtr Affinity;
        public uint PriorityClass;
        public uint SchedulingClass;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct IoCounters
    {
        public ulong ReadOperationCount;
        public ulong WriteOperationCount;
        public ulong OtherOperationCount;
        public ulong ReadTransferCount;
        public ulong WriteTransferCount;
        public ulong OtherTransferCount;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct ExtendedLimits
    {
        public BasicLimits BasicLimitInformation;
        public IoCounters IoInfo;
        public UIntPtr ProcessMemoryLimit;
        public UIntPtr JobMemoryLimit;
        public UIntPtr PeakProcessMemoryUsed;
        public UIntPtr PeakJobMemoryUsed;
    }

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true, ExactSpelling = true)]
    private static extern SafeFileHandle CreateJobObjectW(IntPtr attributes, string name);

    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool SetInformationJobObject(SafeFileHandle job, int informationClass, ref ExtendedLimits information, uint size);

    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool AssignProcessToJobObject(SafeFileHandle job, SafeProcessHandle process);

    [DllImport("libc", SetLastError = true)]
    private static extern int kill(int processGroup, int signal);

    /// <summary>Runs a probe with one deadline for the process and both bounded streams.</summary>
    /// <param name="info">The clean, redirected process configuration.</param>
    /// <param name="timeoutMilliseconds">The total probe deadline.</param>
    /// <param name="maximumCharacters">The maximum characters accepted per stream.</param>
    /// <returns>The successful standard output.</returns>
    public static string Run(ProcessStartInfo info, int timeoutMilliseconds, int maximumCharacters) =>
        RunAsync(info, timeoutMilliseconds, maximumCharacters).GetAwaiter().GetResult();

    private static async Task<string> RunAsync(ProcessStartInfo info, int timeoutMilliseconds, int maximumCharacters)
    {
        using var deadline = new CancellationTokenSource(timeoutMilliseconds);
        using var job = OperatingSystem.IsWindows() ? OpenJob() : null;
        using var process = Process.Start(info) ?? throw new InvalidOperationException("Native probe could not start");
        var processId = process.Id;
        if (job is not null && !AssignProcessToJobObject(job, process.SafeHandle))
        {
            if (!process.HasExited)
                process.Kill(entireProcessTree: true);
            throw new InvalidOperationException("Native probe could not join its job");
        }

        var standardOutput = ReadBoundedAsync(process.StandardOutput, maximumCharacters, deadline.Token);
        var standardError = ReadBoundedAsync(process.StandardError, maximumCharacters, deadline.Token);
        var exit = process.WaitForExitAsync(deadline.Token);
        var all = Task.WhenAll(standardOutput, standardError, exit);
        try
        {
            await all.WaitAsync(deadline.Token).ConfigureAwait(false);
            if (process.ExitCode != 0)
                throw new InvalidOperationException($"Native probe failed ({process.ExitCode})");
            return await standardOutput.ConfigureAwait(false);
        }
        catch (OperationCanceledException) when (deadline.IsCancellationRequested)
        {
            throw new TimeoutException("Native probe timed out");
        }
        finally
        {
            if (job is not null)
                job.Dispose();
            else if (OperatingSystem.IsLinux() || OperatingSystem.IsMacOS())
                _ = kill(-processId, SignalKill);

            if (job is null && !process.HasExited)
            {
                try { process.Kill(entireProcessTree: true); }
                catch (InvalidOperationException) when (process.HasExited) { }
            }
            deadline.Cancel();
            process.StandardOutput.Dispose();
            process.StandardError.Dispose();
            _ = all.ContinueWith(static task => { _ = task.Exception; },
                CancellationToken.None, TaskContinuationOptions.OnlyOnFaulted | TaskContinuationOptions.ExecuteSynchronously,
                TaskScheduler.Default);
        }
    }

    private static SafeFileHandle OpenJob()
    {
        var job = CreateJobObjectW(IntPtr.Zero, null);
        if (job.IsInvalid)
        {
            job.Dispose();
            throw new InvalidOperationException("Native probe could not create its job");
        }
        var limits = new ExtendedLimits { BasicLimitInformation = new BasicLimits { LimitFlags = KillOnJobClose } };
        if (!SetInformationJobObject(job, ExtendedLimitInformation, ref limits, (uint)Marshal.SizeOf<ExtendedLimits>()))
        {
            job.Dispose();
            throw new InvalidOperationException("Native probe could not configure its job");
        }
        return job;
    }

    private static async Task<string> ReadBoundedAsync(StreamReader reader, int maximum, CancellationToken cancellationToken)
    {
        var buffer = new char[512];
        var result = new StringBuilder();
        while (true)
        {
            var count = await reader.ReadAsync(buffer.AsMemory(), cancellationToken).ConfigureAwait(false);
            if (count == 0)
                return result.ToString();
            if (count > maximum - result.Length)
                throw new InvalidOperationException("Native probe output exceeds its ceiling");
            result.Append(buffer, 0, count);
        }
    }
}
