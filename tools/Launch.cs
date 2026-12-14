using System;
using System.Diagnostics;
using System.IO;
using System.Reflection;
[assembly: AssemblyTitle("skeet-current launcher")]
[assembly: AssemblyVersion("1.0.0.0")]
[assembly: AssemblyFileVersion("1.0.0.0")]
class Launch {
    static int Main(string[] args) {
        try {
            var root = AppDomain.CurrentDomain.BaseDirectory;
            var script = Path.Combine(root, "tools", "Start.ps1");
            var dll = Path.Combine(root, "bin", "skeet_client.dll");
            if (!File.Exists(script)) throw new FileNotFoundException("tools\\Start.ps1 is missing.");
            if (!File.Exists(dll)) throw new FileNotFoundException("bin\\skeet_client.dll is missing. Run build.ps1 first.");
            Console.WriteLine("skeet-current | restart CS:GO before switching builds.");
            var ps = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Windows), "System32", "WindowsPowerShell", "v1.0", "powershell.exe");
            var extra = args.Length > 0 && (args[0] == "-Check" || args[0] == "-Inspect") ? " " + args[0] : "";
            var start = new ProcessStartInfo(ps, "-NoLogo -NoProfile -ExecutionPolicy Bypass -File \"" + script + "\"" + extra);
            start.WorkingDirectory = root;
            start.UseShellExecute = false;
            using (var process = Process.Start(start)) {
                process.WaitForExit();
                if (process.ExitCode != 0) { Console.WriteLine("Press Enter to close."); Console.ReadLine(); }
                return process.ExitCode;
            }
        } catch (Exception e) {
            Console.Error.WriteLine(e.Message);
            Console.ReadLine();
            return 1;
        }
    }
}
