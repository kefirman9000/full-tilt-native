# Makes the two parts of the Visual Pinball converter:
#   FullTiltTables.pyz     our own code (vpx/), in every release zip
#   FullTiltConverter.zip  python.org's embeddable Python with numpy, pillow and olefile; the launcher fetches it once
#                          from the latest release, so every release must carry it
$ErrorActionPreference = 'Stop'
$python = '3.12.10'
Invoke-WebRequest "https://www.python.org/ftp/python/$python/python-$python-embed-amd64.zip" -OutFile python-embed.zip
if (Test-Path converter) { Remove-Item -Recurse -Force converter }
Expand-Archive python-embed.zip -DestinationPath converter
python -m pip install --quiet --target converter/Lib/site-packages --only-binary=:all: --platform win_amd64 --python-version 3.12 --implementation cp numpy==2.2.6 pillow==11.3.0 olefile==0.47
if ($LASTEXITCODE) { exit 1 }
Add-Content converter/python312._pth 'Lib/site-packages'
# tests, headers and tools are not needed
Get-ChildItem converter/Lib/site-packages -Recurse -Directory | Where-Object { $_.Name -in 'tests', 'include', 'bin' } | Remove-Item -Recurse -Force
Get-ChildItem converter/Lib/site-packages -Recurse -Include *.lib, *.pyi | Remove-Item -Force

$code = 'converter_code'
if (Test-Path $code) { Remove-Item -Recurse -Force $code }
New-Item -ItemType Directory "$code/wiring" | Out-Null
Copy-Item vpx/*.py $code
Copy-Item vpx/wiring/*.txt "$code/wiring"
python -m zipapp $code -m library:main -o FullTiltTables.pyz
if ($LASTEXITCODE) { exit 1 }

# run it as the launcher does
New-Item -ItemType Directory -Force 'converter test/tables' | Out-Null
& converter/python.exe -I -u -X utf8 FullTiltTables.pyz --check
if ($LASTEXITCODE) { exit 1 }
& converter/python.exe -I -u -X utf8 FullTiltTables.pyz (Resolve-Path 'converter test').Path
if ($LASTEXITCODE) { exit 1 }
Get-Content 'converter test/VPX tables/_data/state.txt'
Get-ChildItem converter -Recurse -Directory -Filter __pycache__ | Remove-Item -Recurse -Force
Compress-Archive -Path converter/* -DestinationPath FullTiltConverter.zip -Force
'FullTiltConverter.zip: {0:N1} MB' -f ((Get-Item FullTiltConverter.zip).Length / 1MB)
