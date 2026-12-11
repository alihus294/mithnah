// Extracts, for every P/Invoke function in Microsoft's win32metadata (Windows.Win32.winmd), the DLL, the
// exported entry-point name and the SupportedOSPlatform attribute ("windows6.1", "windows10.0.10240", ...).
// Usage: dotnet run -- <Windows.Win32.winmd> <out.json>
using System.Reflection.Metadata;
using System.Reflection.PortableExecutable;
using System.Text.Json;

if (args.Length != 2) { Console.Error.WriteLine("usage: osdb <winmd> <out.json>"); return 2; }
using var fs = File.OpenRead(args[0]);
using var pe = new PEReader(fs);
var md = pe.GetMetadataReader();

string TypeNameOfCtor(EntityHandle ctor)
{
    if (ctor.Kind == HandleKind.MemberReference)
    {
        var mr = md.GetMemberReference((MemberReferenceHandle)ctor);
        if (mr.Parent.Kind == HandleKind.TypeReference)
            return md.GetString(md.GetTypeReference((TypeReferenceHandle)mr.Parent).Name);
    }
    else if (ctor.Kind == HandleKind.MethodDefinition)
    {
        var def = md.GetMethodDefinition((MethodDefinitionHandle)ctor);
        return md.GetString(md.GetTypeDefinition(def.GetDeclaringType()).Name);
    }
    return "";
}

// SupportedOSPlatform values seen in win32metadata: "windows5.0", "windows5.1.2600", "windows6.0.6000", "windows6.1",
// "windows8.0", "windows8.1", "windows10.0.10240", ..., plus the server-era names "windowsserver2008" etc.
// Normalised to "major.minor" (Windows 10 builds collapse to "10.0": the audit only needs the Win7 boundary).
string? Norm(string plat)
{
    if (!plat.StartsWith("windows")) return null;
    var v = plat.Substring(7);
    switch (v)
    {
        case "server2000": return "5.0";
        case "server2003": return "5.2";
        case "server2008": return "6.0";
        case "server2008r2": return "6.1";
        case "server2012": return "6.2";
        case "server2012r2": return "6.3";
        case "server2016": return "10.0";
    }
    var p = v.Split('.');
    // Windows 8 / 8.1 marketing versions are NT 6.2 / 6.3 (Windows 7 is already written as "6.1", Windows 10 as "10.0")
    if (v == "8.0") return "6.2";
    if (v == "8.1") return "6.3";
    if (p.Length >= 1 && int.TryParse(p[0], out var maj))
        return maj + "." + (p.Length > 1 && int.TryParse(p[1], out var min) ? min : 0);
    return "?" + v;
}
(int, int) Key(string n) { var p = n.TrimStart('?').Split('.'); return (int.TryParse(p[0], out var a) ? a : 99, p.Length > 1 && int.TryParse(p[1], out var b) ? b : 0); }

var dlls = new SortedDictionary<string, SortedDictionary<string, string>>();
int total = 0, withAttr = 0;
foreach (var mh in md.MethodDefinitions)
{
    var m = md.GetMethodDefinition(mh);
    var imp = m.GetImport();
    if (imp.Module.IsNil) continue;
    var dll = md.GetString(md.GetModuleReference(imp.Module).Name).ToLowerInvariant();
    if (!dll.EndsWith(".dll") && !dll.EndsWith(".drv") && !dll.EndsWith(".exe")) dll += ".dll";
    var entry = imp.Name.IsNil ? md.GetString(m.Name) : md.GetString(imp.Name);
    string? best = null;
    foreach (var cah in m.GetCustomAttributes())
    {
        var ca = md.GetCustomAttribute(cah);
        if (TypeNameOfCtor(ca.Constructor) != "SupportedOSPlatformAttribute") continue;
        var br = md.GetBlobReader(ca.Value);
        if (br.ReadUInt16() != 1) continue;
        var plat = br.ReadSerializedString();
        var n = plat == null ? null : Norm(plat);
        if (n == null) continue;
        if (best == null || Key(n).CompareTo(Key(best)) < 0) best = n;   // lowest if several
    }
    total++;
    if (best != null) withAttr++;
    if (!dlls.TryGetValue(dll, out var d)) dlls[dll] = d = new SortedDictionary<string, string>(StringComparer.Ordinal);
    var ver = best ?? "";
    // same entry can appear under several wrappers (A/W aliases etc.): keep the lowest known version
    if (!d.TryGetValue(entry, out var old) || (ver != "" && (old == "" || Key(ver).CompareTo(Key(old)) < 0))) d[entry] = ver;
}
var asmName = md.GetString(md.GetAssemblyDefinition().Name);
var ver0 = md.GetAssemblyDefinition().Version.ToString();
var result = new { assembly = asmName, assemblyVersion = ver0, functions = total, functionsWithSupportedOSPlatform = withAttr, dlls };
File.WriteAllText(args[1], JsonSerializer.Serialize(result));
Console.WriteLine($"{asmName} {ver0}: {total} P/Invoke functions, {withAttr} with SupportedOSPlatform, {dlls.Count} DLLs");
return 0;
