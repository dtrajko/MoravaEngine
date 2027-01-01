using System;
using System.Collections.Generic;
using System.IO;
using System.Numerics;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Runtime.Loader;
using System.Threading;

namespace Morava
{
    // What C++ calls in C#; Interop.Initialize fills it in. Same order as ScriptManagedApi in src/Scripting/ScriptApi.h.
    [StructLayout(LayoutKind.Sequential)]
    unsafe struct ManagedApi
    {
        public delegate* unmanaged<char*, int, int> GetRuntimeVersion;
        public delegate* unmanaged<char*, int, int> GetRuntimeDirectory;
        public delegate* unmanaged<char*, int, int> LoadGameAssembly;
        public delegate* unmanaged<int> UnloadGameAssembly;
        public delegate* unmanaged<char*, int, ulong, IntPtr> CreateInstance;
        public delegate* unmanaged<IntPtr, void> DestroyInstance;
        public delegate* unmanaged<IntPtr, int> InvokeCreate;
        public delegate* unmanaged<IntPtr, float, int> InvokeUpdate;
        public delegate* unmanaged<IntPtr, float, int> InvokeFixedUpdate;
        public delegate* unmanaged<IntPtr, int, ulong, Vector3*, Vector3*, int> InvokeCollision;
        public delegate* unmanaged<IntPtr, delegate* unmanaged<IntPtr, NativeFieldReport*, void>, int> DescribeScripts;
        public delegate* unmanaged<IntPtr, char*, int, NativeValue*, int> SetField;
        public delegate* unmanaged<IntPtr, char*, int, NativeValue*, int> GetField;
        public delegate* unmanaged<IntPtr, char*, int, char*, int, int> InvokeAnimationEvent;
        public delegate* unmanaged<IntPtr, char*, int, int> InvokeMethod;
        public delegate* unmanaged<ulong, int> InvokeButtonClicked;
        public delegate* unmanaged<long*, int*, void> GetMemory;
        public delegate* unmanaged<IntPtr, char*, int, float, int> InvokeMethodFloat;
        public delegate* unmanaged<ulong, float, int> InvokeSliderChanged;
        public delegate* unmanaged<IntPtr, char*, int, int, int> InvokeMethodInt;
        public delegate* unmanaged<ulong, int, int> InvokeDropdownChanged;
        public delegate* unmanaged<ulong, char*, int, int> DescribeUIListeners;
        public delegate* unmanaged<char*, int, int, char*, int, int> DescribeMethods;
    }

    // The game's assembly in a context of its own that can be unloaded (hot reload). ScriptCore is the one already
    // loaded, so the game's classes derive from the same Entity type the engine knows; the rest comes from the default
    // context (null).
    sealed class GameLoadContext : AssemblyLoadContext
    {
        public GameLoadContext() : base("Game", isCollectible: true) { }

        protected override Assembly? Load(AssemblyName name)
        {
            Assembly core = typeof(Entity).Assembly;
            return name.Name == core.GetName().Name ? core : null;
        }
    }

    /// <summary>The engine's entry points into C#. Called by the engine only, not by scripts.</summary>
    public static unsafe class Interop
    {
        // C++'s table, read through the pointer: the game's functions are set into it when a game starts
        internal static NativeApi* Native;

        // The table for the functions of a running game: an exception that says so outside one (a script's static
        // constructor, a thread of its own) instead of a call through a null pointer
        internal static NativeApi* Game
        {
            get
            {
                if (Native == null || Native->Time_Get == null)
                    throw new InvalidOperationException("The engine's API works only while the game runs (in a script's methods)");
                return Native;
            }
        }

        static GameLoadContext? s_Context;
        static Assembly? s_Game;
        static readonly HashSet<IntPtr> s_Instances = new();
        // The script instance of each entity that has one: what scripts get for that entity
        static readonly Dictionary<ulong, Entity> s_ByEntity = new();

        // An entity as scripts see it: its script instance when it has one (so `other is Coin coin` works in
        // OnTriggerEnter), else a plain Entity; null for 0 (no entity)
        internal static Entity? EntityFor(ulong id)
        {
            if (id == 0) return null;
            return s_ByEntity.TryGetValue(id, out Entity? script) ? script : new Entity(id);
        }

        // The scripts were compiled ahead into one native library with ScriptCore and the base library (NativeAOT,
        // ScriptCore/Aot): the game is in it already, and nothing can be compiled or loaded while it runs. A constant for that
        // compiler, which leaves out what is only for the other case
        static bool CompiledAhead => !RuntimeFeature.IsDynamicCodeSupported;

        // The first call, from ScriptHost::Initialize: takes the C++ functions, gives the C# ones. 0 when done, 2 when a
        // table's size isn't this code's (a native library built before the engine's table grew). hostfxr finds it by its
        // name, in a native library it is exported as morava_script_init
        [UnmanagedCallersOnly(EntryPoint = "morava_script_init")]
        static int Initialize(NativeApi* native, int nativeSize, ManagedApi* managed, int managedSize)
        {
            if (nativeSize != sizeof(NativeApi) || managedSize != sizeof(ManagedApi)) return 2;
            try
            {
                Native = native;
                managed->GetRuntimeVersion = &GetRuntimeVersion;
                managed->GetRuntimeDirectory = &GetRuntimeDirectory;
                managed->LoadGameAssembly = &LoadGameAssembly;
                managed->UnloadGameAssembly = &UnloadGameAssembly;
                managed->CreateInstance = &CreateInstance;
                managed->DestroyInstance = &DestroyInstance;
                managed->InvokeCreate = &InvokeCreate;
                managed->InvokeUpdate = &InvokeUpdate;
                managed->InvokeFixedUpdate = &InvokeFixedUpdate;
                managed->InvokeCollision = &InvokeCollision;
                managed->DescribeScripts = &DescribeScripts;
                managed->SetField = &SetField;
                managed->GetField = &GetField;
                managed->InvokeAnimationEvent = &InvokeAnimationEvent;
                managed->InvokeMethod = &InvokeMethod;
                managed->InvokeButtonClicked = &InvokeButtonClicked;
                managed->GetMemory = &GetMemory;
                managed->InvokeMethodFloat = &InvokeMethodFloat;
                managed->InvokeSliderChanged = &InvokeSliderChanged;
                managed->InvokeMethodInt = &InvokeMethodInt;
                managed->InvokeDropdownChanged = &InvokeDropdownChanged;
                managed->DescribeUIListeners = &DescribeUIListeners;
                managed->DescribeMethods = &DescribeMethods;
                return 0;
            }
            catch (Exception) { return 1; }
        }

        // A string into a C++ buffer: its length, -1 when it doesn't fit
        static int CopyString(string text, char* buffer, int capacity)
        {
            if (text.Length > capacity) return -1;
            text.AsSpan().CopyTo(new Span<char>(buffer, capacity));
            return text.Length;
        }

        [UnmanagedCallersOnly]
        static int GetRuntimeVersion(char* buffer, int capacity) => CopyString(Environment.Version.ToString(), buffer, capacity);

        // Where the base library came from: the host checks it is the private .NET folder, not an installed one. Empty when it
        // is part of a native library
        [UnmanagedCallersOnly]
        static int GetRuntimeDirectory(char* buffer, int capacity) =>
            CopyString(CompiledAhead ? "" : Path.GetDirectoryName(typeof(object).Assembly.Location) ?? "", buffer, capacity);

        // From bytes, so the file isn't locked and a build can overwrite it while the game is loaded. 0 when loaded. Compiled
        // ahead, the game is the assembly of the file's name, which is in the library
        [UnmanagedCallersOnly]
        static int LoadGameAssembly(char* path, int length)
        {
            try
            {
                if (s_Game != null) { Log.Error("LoadGameAssembly: a game assembly is already loaded"); return 1; }
                string file = new string(path, 0, length);
                if (CompiledAhead)
                {
                    s_Game = Assembly.Load(new AssemblyName(Path.GetFileNameWithoutExtension(file)));
                    return 0;
                }
                string pdb = Path.ChangeExtension(file, ".pdb");
                s_Context = new GameLoadContext();
                using var assembly = new MemoryStream(File.ReadAllBytes(file));
                using var symbols = File.Exists(pdb) ? new MemoryStream(File.ReadAllBytes(pdb)) : null;
                s_Game = s_Context.LoadFromStream(assembly, symbols);
                StartPreparing(s_Game);
                return 0;
            }
            catch (Exception e)
            {
                Log.Error($"LoadGameAssembly: {e.Message}");
                StopPreparing();
                s_Context?.Unload();
                s_Context = null;
                s_Game = null;
                return 1;
            }
        }

        // The game's methods compiled ahead, in the background: .NET compiles a method when it is first called, so the first
        // fight of the shooter compiled the guards' whole combat code in its frames, 10 to 20 ms each (measured 2026-12-15).
        // Generic methods are left to their first call (their type arguments aren't known here)
        static Thread? s_Preparing;
        static volatile bool s_StopPreparing;
        static bool s_CorePrepared; // ScriptCore's own: once, it stays loaded

        static void StartPreparing(Assembly game)
        {
            s_StopPreparing = false;
            s_Preparing = new Thread(() =>
            {
                if (!s_CorePrepared)
                    s_CorePrepared = PrepareMethods(typeof(Entity).Assembly);
                PrepareMethods(game);
            })
            { IsBackground = true, Priority = ThreadPriority.BelowNormal, Name = "Script methods" };
            s_Preparing.Start();
        }

        // Before the game is unloaded: the thread holds its assembly
        static void StopPreparing()
        {
            s_StopPreparing = true;
            s_Preparing?.Join();
            s_Preparing = null;
        }

        // False: stopped before the end
        static bool PrepareMethods(Assembly assembly)
        {
            const BindingFlags Declared = BindingFlags.DeclaredOnly | BindingFlags.Instance | BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic;
            Type?[] types;
            try { types = assembly.GetTypes(); }
            catch (ReflectionTypeLoadException e) { types = e.Types; }
            foreach (Type? type in types)
            {
                if (type == null || type.ContainsGenericParameters)
                    continue;
                foreach (MemberInfo member in type.GetMembers(Declared))
                {
                    if (s_StopPreparing)
                        return false;
                    if (member is not MethodBase method || method.IsAbstract || method.ContainsGenericParameters)
                        continue;
                    try { RuntimeHelpers.PrepareMethod(method.MethodHandle); }
                    catch (Exception) { } // (what can't be compiled says so when the game calls it)
                }
            }
            return true;
        }

        // 0: unloaded and collected; 1: still alive after the GC cycles (something holds the game: a leak); -1: refused,
        // instances still exist
        [UnmanagedCallersOnly]
        static int UnloadGameAssembly()
        {
            try
            {
                if (s_Game == null) return 0;
                if (s_Instances.Count > 0) { Log.Error($"UnloadGameAssembly: {s_Instances.Count} script instances still exist"); return -1; }
                StopPreparing();
                UIButton.ClearListeners(); // they may be the game's code
                UISlider.ClearListeners();
                UIDropdown.ClearListeners();
                if (s_Context == null)
                {
                    s_Game = null; // compiled ahead: it stays in the library
                    return 0;
                }
                WeakReference context = StartUnload();
                for (int i = 0; i < 10 && context.IsAlive; i++)
                {
                    GC.Collect();
                    GC.WaitForPendingFinalizers();
                }
                return context.IsAlive ? 1 : 0;
            }
            catch (Exception e) { Log.Error($"UnloadGameAssembly: {e}"); return 1; }
        }

        // Not inlined: no local of the caller may keep the context alive
        [MethodImpl(MethodImplOptions.NoInlining)]
        static WeakReference StartUnload()
        {
            var context = new WeakReference(s_Context);
            s_Context!.Unload();
            s_Context = null;
            s_Game = null;
            return context;
        }

        // An instance of a script class of the game, for an entity: a GCHandle, IntPtr.Zero when there is no such class or
        // its constructor threw. OnCreate comes later (InvokeCreate): the engine sets the script's fields in between. The
        // type is looked up each time, never cached (it would hold the game's context alive).
        [UnmanagedCallersOnly]
        static IntPtr CreateInstance(char* className, int length, ulong entityId)
        {
            string name = new string(className, 0, length);
            try
            {
                Type? type = s_Game?.GetType(name);
                if (type == null || !ScriptFields.IsScript(type))
                {
                    Log.Error($"CreateInstance: the game has no script class '{name}' (a non-abstract class deriving from Entity)");
                    return IntPtr.Zero;
                }
                var entity = (Entity)Activator.CreateInstance(type)!;
                entity.Id = entityId;
                IntPtr handle = GCHandle.ToIntPtr(GCHandle.Alloc(entity));
                s_Instances.Add(handle);
                s_ByEntity[entityId] = entity;
                return handle;
            }
            catch (Exception e) { Log.Error($"{name}: {e.InnerException ?? e}"); return IntPtr.Zero; }
        }

        [UnmanagedCallersOnly]
        static void DestroyInstance(IntPtr instance)
        {
            if (!s_Instances.Remove(instance)) return;
            GCHandle handle = GCHandle.FromIntPtr(instance);
            var entity = (Entity)handle.Target!;
            entity.scriptDestroyed = true; // (Entity.IsAlive: static lists of scripts let it go)
            if (s_ByEntity.TryGetValue(entity.Id, out Entity? registered) && ReferenceEquals(registered, entity))
                s_ByEntity.Remove(entity.Id);
            handle.Free();
            // The game is over (or restarts: Scene.Load): its buttons' listeners go with its scripts
            if (s_Instances.Count == 0)
            {
                UIButton.ClearListeners();
                UISlider.ClearListeners();
                UIDropdown.ClearListeners();
            }
        }

        // The script's methods; the collision kinds are ScriptCollisionKind's values (2 + kind)
        enum Method { OnCreate, OnUpdate, OnFixedUpdate, OnCollisionEnter, OnCollisionExit, OnTriggerEnter, OnTriggerExit }

        // An exception must never leave an [UnmanagedCallersOnly] method (it would end the process): it is logged here with
        // the script's class and where it was thrown, and the engine gets 1 instead of 0
        static int Invoke(IntPtr instance, Method method, float dt, ulong other = 0, Vector3 point = default, Vector3 normal = default)
        {
            Entity? entity = null;
            try
            {
                if (!s_Instances.Contains(instance)) { Log.Error($"{method}: not a script instance"); return 1; }
                entity = (Entity)GCHandle.FromIntPtr(instance).Target!;
                switch (method)
                {
                    case Method.OnCreate: entity.OnCreate(); break;
                    case Method.OnUpdate: entity.OnUpdate(dt); break;
                    case Method.OnFixedUpdate: entity.OnFixedUpdate(dt); break;
                    case Method.OnCollisionEnter: entity.OnCollisionEnter(new Collision(EntityFor(other)!, point, normal)); break;
                    case Method.OnCollisionExit: entity.OnCollisionExit(EntityFor(other)!); break;
                    case Method.OnTriggerEnter: entity.OnTriggerEnter(EntityFor(other)!); break;
                    case Method.OnTriggerExit: entity.OnTriggerExit(EntityFor(other)!); break;
                }
                return 0;
            }
            catch (Exception e)
            {
                Log.Error($"{entity?.GetType().Name}.{method}: {e}");
                return 1;
            }
        }

        [UnmanagedCallersOnly]
        static int InvokeCreate(IntPtr instance) => Invoke(instance, Method.OnCreate, 0);

        [UnmanagedCallersOnly]
        static int InvokeUpdate(IntPtr instance, float dt) => Invoke(instance, Method.OnUpdate, dt);

        [UnmanagedCallersOnly]
        static int InvokeFixedUpdate(IntPtr instance, float dt) => Invoke(instance, Method.OnFixedUpdate, dt);

        [UnmanagedCallersOnly]
        static int InvokeCollision(IntPtr instance, int kind, ulong other, Vector3* point, Vector3* normal)
        {
            if (kind < 0 || kind > 3 || other == 0) { Log.Error($"InvokeCollision: no collision kind {kind}, or no other entity"); return 1; }
            return Invoke(instance, Method.OnCollisionEnter + kind, 0, other, *point, *normal);
        }

        [UnmanagedCallersOnly]
        static int InvokeAnimationEvent(IntPtr instance, char* name, int nameLength, char* state, int stateLength)
        {
            Entity? entity = null;
            try
            {
                if (!s_Instances.Contains(instance)) { Log.Error("OnAnimationEvent: not a script instance"); return 1; }
                entity = (Entity)GCHandle.FromIntPtr(instance).Target!;
                entity.OnAnimationEvent(new AnimationEvent(new string(name, 0, nameLength), new string(state, 0, stateLength)));
                return 0;
            }
            catch (Exception e)
            {
                Log.Error($"{entity?.GetType().Name}.OnAnimationEvent: {e}");
                return 1;
            }
        }

        // A button's On Click method (Inspector): an instance method without parameters, public or not, of the script's class
        // or a base class. 0 called, 1 threw, 2 no such method. Looked up each time, never cached (the game's context)
        [UnmanagedCallersOnly]
        static int InvokeMethod(IntPtr instance, char* name, int length)
        {
            string method = new string(name, 0, length);
            Entity? entity = null;
            try
            {
                if (!s_Instances.Contains(instance)) { Log.Error($"{method}: not a script instance"); return 1; }
                entity = (Entity)GCHandle.FromIntPtr(instance).Target!;
                for (Type? type = entity.GetType(); type != null && type != typeof(Entity); type = type.BaseType)
                {
                    MethodInfo? info = type.GetMethod(method, BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic |
                        BindingFlags.DeclaredOnly, null, Type.EmptyTypes, null);
                    if (info != null)
                    {
                        info.Invoke(entity, null);
                        return 0;
                    }
                }
                return 2;
            }
            catch (TargetInvocationException e)
            {
                Log.Error($"{entity?.GetType().Name}.{method}: {e.InnerException ?? e}");
                return 1;
            }
            catch (Exception e)
            {
                Log.Error($"{entity?.GetType().Name}.{method}: {e}");
                return 1;
            }
        }

        // A slider's On Value Changed method (Inspector): an instance method with one float parameter, public or not, of the
        // script's class or a base class. 0 called, 1 threw, 2 no such method
        [UnmanagedCallersOnly]
        static int InvokeMethodFloat(IntPtr instance, char* name, int length, float value) =>
            InvokeMethodWith(instance, new string(name, 0, length), typeof(float), value);

        // A drop-down's On Value Changed method: as a slider's, with one int parameter (the chosen option)
        [UnmanagedCallersOnly]
        static int InvokeMethodInt(IntPtr instance, char* name, int length, int value) =>
            InvokeMethodWith(instance, new string(name, 0, length), typeof(int), value);

        static int InvokeMethodWith(IntPtr instance, string method, Type parameter, object value)
        {
            Entity? entity = null;
            try
            {
                if (!s_Instances.Contains(instance)) { Log.Error($"{method}: not a script instance"); return 1; }
                entity = (Entity)GCHandle.FromIntPtr(instance).Target!;
                for (Type? type = entity.GetType(); type != null && type != typeof(Entity); type = type.BaseType)
                {
                    MethodInfo? info = type.GetMethod(method, BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic |
                        BindingFlags.DeclaredOnly, null, new[] { parameter }, null);
                    if (info != null)
                    {
                        info.Invoke(entity, new object[] { value });
                        return 0;
                    }
                }
                return 2;
            }
            catch (TargetInvocationException e)
            {
                Log.Error($"{entity?.GetType().Name}.{method}: {e.InnerException ?? e}");
                return 1;
            }
            catch (Exception e)
            {
                Log.Error($"{entity?.GetType().Name}.{method}: {e}");
                return 1;
            }
        }

        [UnmanagedCallersOnly]
        static int InvokeSliderChanged(ulong slider, float value)
        {
            try { return UISlider.RaiseValueChanged(slider, value) ? 0 : 1; }
            catch (Exception e) { Log.Error($"UISlider.ValueChanged: {e}"); return 1; }
        }

        [UnmanagedCallersOnly]
        static int InvokeDropdownChanged(ulong dropdown, int value)
        {
            try { return UIDropdown.RaiseValueChanged(dropdown, value) ? 0 : 1; }
            catch (Exception e) { Log.Error($"UIDropdown.ValueChanged: {e}"); return 1; }
        }

        [UnmanagedCallersOnly]
        static int InvokeButtonClicked(ulong button)
        {
            try { return UIButton.RaiseClicked(button) ? 0 : 1; }
            catch (Exception e) { Log.Error($"UIButton.Clicked: {e}"); return 1; }
        }

        // Who listens to the UI's events (the editor's Inspector: "Handled in code"), for one element or all (0): a line per
        // listener, "element \t event \t entity \t class \t method \t lambda", event 0 a button's Clicked, 1 a slider's
        // ValueChanged, 2 a drop-down's; entity: the script instance whose method it is (0: none, a static method); lambda 1
        // when the method is a lambda written inside the named one. The length written, -1 when it doesn't fit
        [UnmanagedCallersOnly]
        static int DescribeUIListeners(ulong element, char* buffer, int capacity)
        {
            try
            {
                var text = new System.Text.StringBuilder();
                void Add(int kind, IEnumerable<KeyValuePair<ulong, Delegate?>> listeners)
                {
                    foreach (var pair in listeners)
                    {
                        if ((element != 0 && pair.Key != element) || pair.Value == null) continue;
                        foreach (Delegate listener in pair.Value.GetInvocationList())
                        {
                            DescribeListener(listener, out ulong entity, out string className, out string method, out bool lambda);
                            text.Append(pair.Key).Append('\t').Append(kind).Append('\t').Append(entity).Append('\t').Append(className)
                                .Append('\t').Append(method).Append('\t').Append(lambda ? 1 : 0).Append('\n');
                        }
                    }
                }
                Add(0, UIButton.Listeners());
                Add(1, UISlider.Listeners());
                Add(2, UIDropdown.Listeners());
                return CopyString(text.ToString(), buffer, capacity);
            }
            catch (Exception e) { Log.Error($"DescribeUIListeners: {e}"); return 0; }
        }

        // A listener as people wrote it: the script's class and method, also for a lambda (the compiler puts it in a class of
        // its own, "<>c__DisplayClass..." or "<>c", with a name such as "<OnCreate>b__12_0": OnCreate, as a lambda)
        static void DescribeListener(Delegate listener, out ulong entity, out string className, out string method, out bool lambda)
        {
            MethodInfo info = listener.Method;
            object? target = listener.Target;
            Type? type = info.DeclaringType;
            while (type != null && type.IsNested && type.Name.StartsWith("<", StringComparison.Ordinal))
                type = type.DeclaringType;
            className = type?.FullName ?? "?";
            method = info.Name;
            lambda = false;
            if (method.StartsWith("<", StringComparison.Ordinal))
            {
                int end = method.IndexOf('>');
                method = end > 1 ? method.Substring(1, end - 1) : method;
                lambda = true;
            }
            // The script instance: the target itself, or the one a lambda's closure captured (this)
            if (target != null && target is not Entity)
            {
                foreach (FieldInfo field in target.GetType().GetFields(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic))
                {
                    if (field.GetValue(target) is Entity captured && field.Name.Contains("this", StringComparison.Ordinal))
                    {
                        target = captured;
                        break;
                    }
                }
            }
            entity = target is Entity script ? script.Id : 0;
        }

        // The methods a UI element can call on a script class (the Inspector's Method list): instance methods, public or
        // not, of the class and its base classes up to Entity, with no parameters (parameters 0: a button), one float (1: a
        // slider) or one int (2: a drop-down); not the engine's own (OnCreate, OnUpdate, ...) nor property accessors. Names a
        // line each; the length written, -1 when it doesn't fit, 0 without such a class
        [UnmanagedCallersOnly]
        static int DescribeMethods(char* className, int length, int parameters, char* buffer, int capacity)
        {
            try
            {
                Type? type = s_Game?.GetType(new string(className, 0, length));
                if (type == null) return 0;
                Type[] wanted = parameters == 1 ? new[] { typeof(float) } : parameters == 2 ? new[] { typeof(int) } : Type.EmptyTypes;
                var names = new SortedSet<string>(StringComparer.Ordinal);
                for (; type != null && type != typeof(Entity); type = type.BaseType)
                {
                    foreach (MethodInfo info in type.GetMethods(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly))
                    {
                        if (info.IsSpecialName || info.IsGenericMethodDefinition || info.Name.StartsWith("<", StringComparison.Ordinal) ||
                            Enum.IsDefined(typeof(Method), info.Name) || info.GetCustomAttribute<CompilerGeneratedAttribute>() != null)
                            continue;
                        ParameterInfo[] given = info.GetParameters();
                        if (given.Length != wanted.Length) continue;
                        bool same = true;
                        for (int i = 0; i < given.Length; i++) same &= given[i].ParameterType == wanted[i];
                        if (same) names.Add(info.Name);
                    }
                }
                return CopyString(string.Join("\n", names), buffer, capacity);
            }
            catch (Exception e) { Log.Error($"DescribeMethods: {e}"); return 0; }
        }

        // The managed heap now (bytes, without collecting) and the garbage collections since startup, for the debug overlay
        [UnmanagedCallersOnly]
        static void GetMemory(long* bytes, int* collections)
        {
            *bytes = GC.GetTotalMemory(false);
            *collections = GC.CollectionCount(0);
        }

        // The game's script classes and their fields, for the editor (ScriptFields.Describe): how many classes, -1 on an error
        [UnmanagedCallersOnly]
        static int DescribeScripts(IntPtr user, delegate* unmanaged<IntPtr, NativeFieldReport*, void> report)
        {
            try { return s_Game != null ? ScriptFields.Describe(s_Game, user, report) : 0; }
            catch (Exception e) { Log.Error($"DescribeScripts: {e}"); return -1; }
        }

        [UnmanagedCallersOnly]
        static int SetField(IntPtr instance, char* name, int length, NativeValue* value)
        {
            string field = new string(name, 0, length);
            try
            {
                if (!s_Instances.Contains(instance)) { Log.Error($"SetField {field}: not a script instance"); return 1; }
                return ScriptFields.Set((Entity)GCHandle.FromIntPtr(instance).Target!, field, value) ? 0 : 1;
            }
            catch (Exception e) { Log.Error($"SetField {field}: {e}"); return 1; }
        }

        [UnmanagedCallersOnly]
        static int GetField(IntPtr instance, char* name, int length, NativeValue* value)
        {
            string field = new string(name, 0, length);
            try
            {
                if (!s_Instances.Contains(instance)) return 1;
                return ScriptFields.Get((Entity)GCHandle.FromIntPtr(instance).Target!, field, value) ? 0 : 1;
            }
            catch (Exception e) { Log.Error($"GetField {field}: {e}"); return 1; }
        }
    }
}
