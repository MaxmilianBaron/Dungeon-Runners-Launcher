using System.ComponentModel;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Runtime.Versioning;
using System.Text;
using Microsoft.Win32.SafeHandles;

namespace DungeonRunners.Client;

[SupportedOSPlatform("windows")]
internal static class WindowsGameProcess
{
    public static bool Matches(Process process, string root)
    {
        var executable = SafeFiles.Under(root, "DungeonRunners.exe");
        try
        {
            var path = new StringBuilder(32768);
            var length = path.Capacity;
            return QueryFullProcessImageNameW(process.SafeHandle, 0, path, ref length)
                && string.Equals(path.ToString(), executable, StringComparison.OrdinalIgnoreCase);
        }
        catch (Exception error) when (error is Win32Exception or InvalidOperationException) { return false; }
    }

    public static IntPtr FindWindow(int processId, bool visibleOnly)
    {
        var result = IntPtr.Zero;
        var name = new StringBuilder(128);
        EnumWindows((window, _) =>
        {
            if (visibleOnly && !IsWindowVisible(window) || !OwnsWindow(window, processId)) return true;
            name.Clear();
            if (GetClassNameW(window, name, name.Capacity) == 0 || name.ToString() != "DRMainWindow") return true;
            result = window;
            return false;
        }, IntPtr.Zero);
        return result;
    }

    public static bool OwnsWindow(IntPtr window, int processId) =>
        GetWindowThreadProcessId(window, out var owner) != 0 && owner == processId;

    private delegate bool WindowCallback(IntPtr window, IntPtr parameter);
    [DllImport("user32.dll")] private static extern bool EnumWindows(WindowCallback callback, IntPtr parameter);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr window, out int owner);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern int GetClassNameW(IntPtr window, StringBuilder name, int capacity);
    [DllImport("user32.dll")] private static extern bool IsWindowVisible(IntPtr window);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool QueryFullProcessImageNameW(SafeProcessHandle process, uint flags, StringBuilder path, ref int length);
}
