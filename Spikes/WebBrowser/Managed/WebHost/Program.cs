using System;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;

// The program in the browser: .NET starts, the engine is C++ code linked into the same WebAssembly module
unsafe static partial class Program
{
    [DllImport("spike")] static extern int Spike_ScriptTest(IntPtr initialize);
    [DllImport("spike")] static extern int Spike_LoadGameTest(char* path, int length);
#if SPIKE_ENGINE
    [DllImport("spike")] static extern int Spike_EngineTest();
#endif

    static int Main()
    {
        // The desktop finds Interop.Initialize through hostfxr; here .NET is the one that starts
        Type interop = typeof(Morava.Interop);
        const BindingFlags Private = BindingFlags.NonPublic | BindingFlags.Static;
        delegate* unmanaged<Morava.NativeApi*, Morava.ManagedApi*, int> initialize = &Morava.Interop.Initialize;
        // The game's assembly is part of the build: compiled ahead with it, never unloaded
        FieldInfo game = interop.GetField("s_Game", Private)!;
        game.SetValue(null, typeof(Sample.Spinner).Assembly);
        int failures = Spike_ScriptTest((IntPtr)initialize);

        // From bytes, if the page gave the file
        if (File.Exists("/Sample.dll"))
        {
            game.SetValue(null, null);
            fixed (char* path = "/Sample.dll") Spike_LoadGameTest(path, "/Sample.dll".Length);
            game.SetValue(null, typeof(Sample.Spinner).Assembly);
        }
#if SPIKE_ENGINE
        failures = Spike_EngineTest();
#endif
        Console.WriteLine($"SPIKE DONE: {failures} failures");
        return failures;
    }
}
