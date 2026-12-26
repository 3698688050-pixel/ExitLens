param([string] $OutputName = 'ExitLens.exe')
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    New-Item -ItemType Directory -Path out -Force | Out-Null
    windres.exe --codepage=65001 app.rc -O coff -o out/ui.o
    if ($LASTEXITCODE) { throw 'Resource compilation failed' }
    $flags = @('-std=c++20','-O2','-DNDEBUG','-DUNICODE','-D_UNICODE','-static','-s','-Ivendor/json-3.12.0/single_include','-fmax-errors=5')
    $libs = @('-lwinhttp','-lws2_32','-liphlpapi','-lshell32','-lgdi32','-ladvapi32','-luser32')
    g++.exe @flags -c network.cpp -o out/network.o
    if ($LASTEXITCODE) { throw 'Network compilation failed' }
    g++.exe @flags -municode -mwindows main.cpp out/network.o out/ui.o -o "out/$OutputName" @libs
    if ($LASTEXITCODE) { throw 'UI compilation failed' }
    g++.exe @flags tests.cpp out/network.o out/ui.o -o out/tests.exe @libs
    if ($LASTEXITCODE) { throw 'Test compilation failed' }
    & .\out\tests.exe
    if ($LASTEXITCODE) { throw 'Tests failed' }
} finally { Pop-Location }
