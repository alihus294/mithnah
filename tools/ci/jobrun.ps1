# Job Object helper shared by footprint.ps1 and coldstart.ps1 (dot-source it: . .\jobrun.ps1). Windows PowerShell 5.1 compatible.
# [JobRun]::StartInJob(exe, args, affinityMask, cpuRate, memBytes, cwd) starts a process inside a Job Object with a hard CPU cap (cpuRate 0: none).
Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
public static class JobRun {
  [StructLayout(LayoutKind.Sequential)] struct BASIC { public long PerProcessUserTimeLimit, PerJobUserTimeLimit; public uint LimitFlags; public UIntPtr MinWS, MaxWS; public uint ActiveProcessLimit; public UIntPtr Affinity; public uint PriorityClass, SchedulingClass; }
  [StructLayout(LayoutKind.Sequential)] struct IOC { public ulong a, b, c, d, e, f; }
  [StructLayout(LayoutKind.Sequential)] struct EXT { public BASIC Basic; public IOC Io; public UIntPtr ProcessMemoryLimit, JobMemoryLimit, PeakProcessMemoryUsed, PeakJobMemoryUsed; }
  [StructLayout(LayoutKind.Sequential)] struct CPURATE { public uint ControlFlags; public uint CpuRate; }
  [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] struct STARTUPINFO { public int cb; public string r, d, t; public int x, y, xs, ys, xc, yc, fill, flags; public short show, res2; public IntPtr res2p, hin, hout, herr; }
  [StructLayout(LayoutKind.Sequential)] struct PI { public IntPtr hProcess, hThread; public int pid, tid; }
  [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern IntPtr CreateJobObject(IntPtr a, string name);
  [DllImport("kernel32.dll", SetLastError = true)] static extern bool SetInformationJobObject(IntPtr job, int cls, IntPtr info, int len);
  [DllImport("kernel32.dll", SetLastError = true)] static extern bool AssignProcessToJobObject(IntPtr job, IntPtr proc);
  [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool CreateProcess(string app, string cmd, IntPtr pa, IntPtr ta, bool inh, uint flags, IntPtr env, string cwd, ref STARTUPINFO si, out PI pi);
  [DllImport("kernel32.dll")] static extern uint ResumeThread(IntPtr t);
  [DllImport("kernel32.dll")] static extern uint WaitForSingleObject(IntPtr h, uint ms);
  [DllImport("kernel32.dll")] static extern bool GetExitCodeProcess(IntPtr h, out uint code);
  [DllImport("kernel32.dll")] static extern bool TerminateProcess(IntPtr h, uint code);
  [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
  public static IntPtr Job; public static IntPtr Proc; public static int Pid;
  static void Set(int cls, object s) {
    int n = Marshal.SizeOf(s.GetType()); IntPtr p = Marshal.AllocHGlobal(n);
    try { Marshal.StructureToPtr(s, p, false); if (!SetInformationJobObject(Job, cls, p, n)) throw new Win32Exception(Marshal.GetLastWin32Error(), "SetInformationJobObject " + cls); }
    finally { Marshal.FreeHGlobal(p); }
  }
  // affinityMask: 1 = single core. cpuRate: hard cap in 1/100 percent of TOTAL system CPU (0: no cap). memBytes: per-process commit limit.
  public static int StartInJob(string exe, string args, ulong affinityMask, uint cpuRate, ulong memBytes, string cwd) {
    Job = CreateJobObject(IntPtr.Zero, null);
    if (Job == IntPtr.Zero) throw new Win32Exception();
    EXT e = new EXT();
    e.Basic.LimitFlags = 0x10 /*AFFINITY*/ | 0x100 /*PROCESS_MEMORY*/ | 0x2000 /*KILL_ON_JOB_CLOSE*/;
    e.Basic.Affinity = new UIntPtr(affinityMask); e.ProcessMemoryLimit = new UIntPtr(memBytes);
    Set(9, e);
    if (cpuRate > 0) { CPURATE c = new CPURATE(); c.ControlFlags = 1 /*ENABLE*/ | 4 /*HARD_CAP*/; c.CpuRate = cpuRate; Set(15, c); }   // 0: no CPU cap (capped-run.ps1 -CpuPercentOfOneCore 0)
    STARTUPINFO si = new STARTUPINFO(); si.cb = Marshal.SizeOf(typeof(STARTUPINFO)); PI pi;
    if (!CreateProcess(exe, "\"" + exe + "\" " + args, IntPtr.Zero, IntPtr.Zero, false, 0x4 /*SUSPENDED*/, IntPtr.Zero, cwd, ref si, out pi)) throw new Win32Exception();
    if (!AssignProcessToJobObject(Job, pi.hProcess)) { int err = Marshal.GetLastWin32Error(); TerminateProcess(pi.hProcess, 1); throw new Win32Exception(err, "AssignProcessToJobObject"); }
    ResumeThread(pi.hThread); CloseHandle(pi.hThread);
    Proc = pi.hProcess; Pid = pi.pid; return pi.pid;
  }
  // Start another process inside the already created job (same limits and shared CPU cap).
  public static int AddProcess(string exe, string args, string cwd) {
    STARTUPINFO si = new STARTUPINFO(); si.cb = Marshal.SizeOf(typeof(STARTUPINFO)); PI pi;
    if (!CreateProcess(exe, "\"" + exe + "\" " + args, IntPtr.Zero, IntPtr.Zero, false, 0x4, IntPtr.Zero, cwd, ref si, out pi)) throw new Win32Exception();
    if (!AssignProcessToJobObject(Job, pi.hProcess)) { int err = Marshal.GetLastWin32Error(); TerminateProcess(pi.hProcess, 1); throw new Win32Exception(err, "AssignProcessToJobObject"); }
    ResumeThread(pi.hThread); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return pi.pid;
  }
  public static bool Wait(int ms) { return WaitForSingleObject(Proc, (uint)ms) == 0; }
  public static int ExitCode() { uint c; GetExitCodeProcess(Proc, out c); return unchecked((int)c); }
  public static void Kill() { TerminateProcess(Proc, 99); }
  public static void Close() { if (Proc != IntPtr.Zero) CloseHandle(Proc); if (Job != IntPtr.Zero) CloseHandle(Job); Proc = IntPtr.Zero; Job = IntPtr.Zero; }
}
'@
