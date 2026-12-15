// Runs the game inside the menu's window.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Media.Effects;
using System.Windows.Media.Imaging;
using System.Windows.Shapes;
using System.Windows.Threading;

namespace MusicMachineMenu
{
    // ------------------------------------------------------------------ the game, inside this window
    // Starts the game with its window hidden, makes that window a child of ours and keeps it the same size as the page.
    class GameHost : HwndHost
    {
        [StructLayout(LayoutKind.Sequential)] struct Rectangle { public int Left, Top, Right, Bottom; }
        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        struct StartupInfo { public int cb; public string a, desktop, title; public int x, y, w, h, cx, cy, fill, flags; public short show, b; public IntPtr c, i, o, e; }
        [StructLayout(LayoutKind.Sequential)] struct ProcessInfo { public IntPtr process, thread; public int pid, tid; }
        delegate bool WindowProc(IntPtr window, IntPtr data);
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        static extern bool CreateProcess(string app, StringBuilder command, IntPtr pa, IntPtr ta, bool inherit, uint flags, IntPtr env, string dir, ref StartupInfo si, out ProcessInfo pi);
        [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
        [DllImport("kernel32.dll")] static extern uint ResumeThread(IntPtr h);
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode)] static extern IntPtr CreateJobObject(IntPtr a, string name);
        [DllImport("kernel32.dll")] static extern bool AssignProcessToJobObject(IntPtr job, IntPtr process);
        [DllImport("kernel32.dll")] static extern bool SetInformationJobObject(IntPtr job, int cls, IntPtr info, int size);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr CreateWindowEx(int ex, string cls, string name, int style, int x, int y, int w, int h, IntPtr parent, IntPtr menu, IntPtr inst, IntPtr p);
        [DllImport("user32.dll")] static extern bool DestroyWindow(IntPtr w);
        [DllImport("user32.dll")] static extern bool EnumWindows(WindowProc p, IntPtr data);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr w, StringBuilder s, int n);
        [DllImport("user32.dll")] static extern int GetWindowThreadProcessId(IntPtr w, out int pid);
        [DllImport("user32.dll", SetLastError = true)] static extern IntPtr SetParent(IntPtr w, IntPtr parent);
        [DllImport("user32.dll")] static extern int SetWindowLong(IntPtr w, int index, int value);
        [DllImport("user32.dll")] static extern int GetWindowLong(IntPtr w, int index);
        [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr w, IntPtr after, int x, int y, int cx, int cy, uint flags);
        [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr w, out Rectangle r);
        [DllImport("user32.dll")] static extern bool PostMessage(IntPtr w, int msg, IntPtr wp, IntPtr lp);
        [DllImport("user32.dll")] static extern uint MapVirtualKey(uint code, uint type);
        [DllImport("user32.dll")] static extern bool LockSetForegroundWindow(uint code);
        // While the game loads it tries to bring its own window to the front, which would take the keyboard away from us.
        public static void KeepFront(bool on) { LockSetForegroundWindow(on ? 1u : 2u); }

        [StructLayout(LayoutKind.Sequential)] struct PowerThrottling { public uint Version, ControlMask, StateMask; }
        [DllImport("kernel32.dll")] static extern bool SetProcessInformation(IntPtr process, int what, ref PowerThrottling info, int size);
        [DllImport("kernel32.dll")] static extern bool SetPriorityClass(IntPtr process, uint cls);

        static readonly IntPtr job = MakeJob();      // if the menu ever crashes, Windows closes the game too
        IntPtr holder, game;
        public Process Process;
        public bool Ready { get { return game != IntPtr.Zero; } }

        static IntPtr MakeJob()
        {
            var j = CreateJobObject(IntPtr.Zero, null);
            int size = IntPtr.Size == 8 ? 144 : 112;
            var info = Marshal.AllocHGlobal(size);
            for (int i = 0; i < size; i++) Marshal.WriteByte(info, i, 0);
            Marshal.WriteInt32(info, 16, 0x2000);    // KILL_ON_JOB_CLOSE
            SetInformationJobObject(j, 9, info, size);
            Marshal.FreeHGlobal(info);
            return j;
        }

        protected override HandleRef BuildWindowCore(HandleRef parent)
        {
            holder = CreateWindowEx(0, "static", "", 0x40000000 | 0x10000000 | 0x02000000 | 0x04000000, 0, 0, 10, 10, parent.Handle, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero);
            return new HandleRef(this, holder);
        }
        protected override void DestroyWindowCore(HandleRef hwnd) { DestroyWindow(hwnd.Handle); }

        public void Start(string exe, string arguments)
        {
            var si = new StartupInfo(); si.cb = Marshal.SizeOf(typeof(StartupInfo)); si.flags = 1; si.show = 0;   // start hidden
            ProcessInfo pi;
            if (!CreateProcess(exe, new StringBuilder("\"" + exe + "\" " + arguments), IntPtr.Zero, IntPtr.Zero, false, 4, IntPtr.Zero, System.IO.Path.GetDirectoryName(exe), ref si, out pi))
                throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
            AssignProcessToJobObject(job, pi.process);
            Process = Process.GetProcessById(pi.pid);
            var keep = Process.Handle;
            // Windows sees the menu as the program in front and may run the game in power-saving mode: ask for full speed instead.
            var full = new PowerThrottling { Version = 1, ControlMask = 1 | 4, StateMask = 0 };      // speed, timer accuracy
            try { SetProcessInformation(pi.process, 4, ref full, 12); SetPriorityClass(pi.process, 0x8000); } catch (EntryPointNotFoundException) { }   // above normal
            ResumeThread(pi.thread);
            CloseHandle(pi.thread); CloseHandle(pi.process);
        }

        // Takes over the game's window as soon as it exists. Returns true once it is inside.
        public bool TryAdopt()
        {
            if (Ready || Process == null || Process.HasExited) return Ready;
            IntPtr found = IntPtr.Zero; int pid = Process.Id;
            EnumWindows((w, d) =>
            {
                int p; GetWindowThreadProcessId(w, out p);
                if (p != pid) return true;
                var c = new StringBuilder(64); GetClassName(w, c, 64);
                if (c.ToString() != "UnrealWindow") return true;
                found = w; return false;
            }, IntPtr.Zero);
            if (found == IntPtr.Zero) return false;
            // child, visible, and disabled: mouse clicks and the keyboard stay with the menu window
            SetWindowLong(found, -16, 0x40000000 | 0x08000000 | 0x04000000 | 0x02000000);
            SetWindowLong(found, -20, GetWindowLong(found, -20) & ~(0x00040000 | 0x00000100 | 0x00000200 | 0x00000001));
            if (SetParent(found, holder) == IntPtr.Zero && Marshal.GetLastWin32Error() != 0) return false;
            game = found;
            Fit();
            return true;
        }

        public void Fit()
        {
            Rectangle r;
            if (!Ready || !GetClientRect(holder, out r) || r.Right < 1 || r.Bottom < 1) return;
            SetWindowPos(game, IntPtr.Zero, 0, 0, r.Right, r.Bottom, 0x0020 | 0x0010 | 0x0040 | 0x4000);   // frame changed, no activate, show, async
        }
        protected override void OnWindowPositionChanged(Rect box) { base.OnWindowPositionChanged(box); Fit(); }

        [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr w, out Rectangle r);
        public bool ScreenRect(out int x, out int y, out int w, out int h)
        {
            Rectangle r; bool ok = GetWindowRect(holder, out r);
            x = r.Left; y = r.Top; w = r.Right - r.Left; h = r.Bottom - r.Top; return ok && w > 0;
        }
        public bool Contains(int px, int py) { int x, y, w, h; return ScreenRect(out x, out y, out w, out h) && px >= x && py >= y && px < x + w && py < y + h; }

        public void Key(int vk, bool down)
        {
            if (!Ready) return;
            uint scan = MapVirtualKey((uint)vk, 0);
            PostMessage(game, down ? 0x100 : 0x101, (IntPtr)vk, (IntPtr)(int)((scan << 16) | 1u | (down ? 0u : 0xC0000000u)));
        }
        public void Tap(int vk) { Key(vk, true); var t = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(60) }; t.Tick += (s, e) => { t.Stop(); Key(vk, false); }; t.Start(); }

        // Asks the game to close; ends it if it hasn't after a few seconds.
        public async Task Stop()
        {
            var p = Process;
            if (p == null) return;
            try
            {
                if (!p.HasExited && Ready) PostMessage(game, 0x10, IntPtr.Zero, IntPtr.Zero);
                for (int i = 0; i < 40 && !p.HasExited && Ready; i++) await Task.Delay(100);
                if (!p.HasExited) p.Kill();
            }
            catch { }
        }
        public void Kill() { try { if (Process != null && !Process.HasExited) Process.Kill(); } catch { } }
    }
}
