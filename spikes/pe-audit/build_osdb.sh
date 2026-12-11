#!/usr/bin/env bash
# Regenerates spikes/pe-audit/win32-minos.json.gz from Microsoft's win32metadata NuGet package.
# Needs: docker (uses mcr.microsoft.com/dotnet/sdk:8.0 to read the .winmd with System.Reflection.Metadata).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
VER="${W32MD_VERSION:-71.0.45-preview}"
SHA256="${W32MD_SHA256:-c26f8ac7190dcd5599d074b534c5e2c1860cca84e107a63090ac22aceb7ad556}"
work="$(mktemp -d)"; trap 'rm -rf "$work"' EXIT
url="https://api.nuget.org/v3-flatcontainer/microsoft.windows.sdk.win32metadata/$VER/microsoft.windows.sdk.win32metadata.$VER.nupkg"
curl -fsSL -o "$work/pkg.nupkg" "$url"
echo "$SHA256  $work/pkg.nupkg" | sha256sum -c -
mkdir "$work/x" && (cd "$work/x" && unzip -q ../pkg.nupkg Windows.Win32.winmd)
cp -r "$here/osdb" "$work/osdb-src"; rm -rf "$work/osdb-src/bin" "$work/osdb-src/obj"
# Runs as root inside the container (dotnet needs a writable global mutex dir); chown the results back afterwards.
docker run --rm -v "$work:/w" -e DOTNET_CLI_HOME=/tmp -e DOTNET_NOLOGO=1 mcr.microsoft.com/dotnet/sdk:8.0 \
  bash -c "cd /w/osdb-src && dotnet run -c Release -- /w/x/Windows.Win32.winmd /w/minos.json; rc=\$?; chown -R $(id -u):$(id -g) /w; exit \$rc"
python3 - "$work/minos.json" "$here/win32-minos.json.gz" "$VER" "$SHA256" "$url" <<'PY'
import gzip, json, sys
src, dst, ver, sha, url = sys.argv[1:]
d = json.load(open(src))
d["source"] = {"package": "Microsoft.Windows.SDK.Win32Metadata", "version": ver, "sha256": sha, "url": url,
               "repo": "https://github.com/microsoft/win32metadata", "attribute": "System.Runtime.Versioning.SupportedOSPlatformAttribute on P/Invoke methods"}
with gzip.open(dst, "wt", encoding="utf-8", compresslevel=9) as f:
    json.dump(d, f, separators=(",", ":"), sort_keys=True)
print("wrote", dst)
PY
