@echo off
rem Builds bin\AtomicsVoxelEngine.exe with MSVC (Visual Studio 2022 Build Tools). Release, AVX (Ivy Bridge+), fast float.
setlocal enabledelayedexpansion
cd /d "%~dp0"
set VCVARS=
for %%E in (BuildTools Community Professional Enterprise) do (
  if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\%%E\VC\Auxiliary\Build\vcvars64.bat" set VCVARS="%ProgramFiles(x86)%\Microsoft Visual Studio\2022\%%E\VC\Auxiliary\Build\vcvars64.bat"
  if exist "%ProgramFiles%\Microsoft Visual Studio\2022\%%E\VC\Auxiliary\Build\vcvars64.bat" set VCVARS="%ProgramFiles%\Microsoft Visual Studio\2022\%%E\VC\Auxiliary\Build\vcvars64.bat"
)
if not defined VCVARS ( echo Visual Studio 2022 C++ build tools not found. & exit /b 1 )
call %VCVARS% >nul
if not exist bin mkdir bin
if not exist obj mkdir obj
rem The planet (beach\): its shaders are compiled with the Vulkan SDK and put inside the program. -O0: the driver does the real
rem optimizing when the game starts; -O here only took minutes.
if not defined VULKAN_SDK ( echo Vulkan SDK not found. & exit /b 1 )
> obj\shaders.h echo #pragma once
>> obj\shaders.h echo #include ^<cstdint^>
>> obj\shaders.h echo namespace spv {
for %%F in (beach\shaders\*.comp beach\shaders\*.vert beach\shaders\*.frag) do (
  "%VULKAN_SDK%\Bin\glslc.exe" --target-env=vulkan1.3 -O0 -I beach\shaders -mfmt=c "%%F" -o "obj\%%~nxF.inc" || set BAD=1
  set N=%%~nF_%%~xF
  set N=!N:_.=_!
  >> obj\shaders.h echo inline constexpr uint32_t !N![] =
  >> obj\shaders.h echo #include "%%~nxF.inc"
  >> obj\shaders.h echo ;
)
rem what draws the world, once more for shader packs: without light (beach\shaders\pack.glsl)
for %%F in (surface surffar body tree prop gear gear_build gear_metal gear_beast gear_home vox voxfar) do (
  "%VULKAN_SDK%\Bin\glslc.exe" --target-env=vulkan1.3 -O0 -DPACK -I beach\shaders -mfmt=c beach\shaders\%%F.frag -o "obj\pack_%%F.frag.inc" || set BAD=1
  >> obj\shaders.h echo inline constexpr uint32_t pack_%%F_frag[] =
  >> obj\shaders.h echo #include "pack_%%F.frag.inc"
  >> obj\shaders.h echo ;
)
>> obj\shaders.h echo }
if defined BAD ( echo A beach shader has an error. & exit /b 1 )
rem the same shaders for DirectX 12 (some minutes the first time, later only what has changed)
where python >nul 2>nul || ( echo Python 3 is needed for the DirectX 12 and OpenGL shaders. & exit /b 1 )
python ..\tools\dx12\translate.py obj || exit /b 1
python ..\tools\opengl\translate.py obj || exit /b 1
cl /nologo /c /O2 /std:c++20 /EHsc /W3 /DNDEBUG /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I obj /I "%VULKAN_SDK%\Include" /Foobj\ beach\dx12.cpp beach\gl.cpp || exit /b 1
cl /nologo /c /O2 /std:c++20 /EHsc /W3 /fp:fast /DNDEBUG /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I obj /I sandbox /I dlss /I "%VULKAN_SDK%\Include" /Foobj\ beach\beachmap.cpp || exit /b 1
rem the pictures behind the start menu, and the recorded sounds (tools\pack_sounds.py)
set REAL=
if exist sound\real.pack set REAL=/dREAL_SOUNDS
rc /nologo %REAL% /fo obj\menu.res menu\menu.rc || exit /b 1
rem The headless sandbox module: pure C++ (no Vulkan or window dependency), used by the bridge in beach\sandbox.inc
for %%F in (sandbox\adapter.cpp sandbox\edit_store.cpp sandbox\geology.cpp sandbox\interaction.cpp sandbox\inventory.cpp sandbox\prospect.cpp sandbox\raycast.cpp sandbox\recipes.cpp sandbox\sandbox_file.cpp sandbox\tunnel.cpp sandbox\tunnel_mesh.cpp) do (
  cl /nologo /c /O2 /std:c++20 /EHsc /W3 /fp:fast /DNDEBUG /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I sandbox /Foobj\ "%%F" || exit /b 1
)
cl /nologo /O2 /Oi /GL /arch:AVX /fp:fast /std:c++17 /EHsc /MP /W3 /wd4244 /wd4267 /wd4305 /wd4996 /DNDEBUG /Foobj\ ^
   src\main.cpp src\glload.cpp obj\beachmap.obj obj\dx12.obj obj\gl.obj obj\menu.res ^
   obj\adapter.obj obj\edit_store.obj obj\geology.obj obj\interaction.obj obj\inventory.obj obj\prospect.obj obj\raycast.obj obj\recipes.obj obj\sandbox_file.obj obj\tunnel.obj obj\tunnel_mesh.obj ^
   /Fe:bin\AtomicsVoxelEngine.exe /link /LTCG /SUBSYSTEM:WINDOWS /LIBPATH:"%VULKAN_SDK%\Lib" /LIBPATH:dlss /DELAYLOAD:vulkan-1.dll winmm.lib nvsdk_ngx_s.lib advapi32.lib user32.lib shell32.lib ole32.lib ^
   d3d12.lib dxgi.lib d3dcompiler.lib delayimp.lib /DELAYLOAD:d3d12.dll /DELAYLOAD:dxgi.dll /DELAYLOAD:D3DCOMPILER_47.dll
if errorlevel 1 exit /b 1
rem NVIDIA DLSS is looked for next to the program
copy /y dlss\nvngx_dlss.dll bin\ >nul
rem the compiler for shader packs
copy /y "%VULKAN_SDK%\Bin\shaderc_shared.dll" bin\ >nul
rem and what it needs of Microsoft's runtime, which not every PC has
for %%D in (msvcp140 vcruntime140 vcruntime140_1) do copy /y "%VCToolsRedistDir%x64\Microsoft.VC143.CRT\%%D.dll" bin\ >nul || ( echo %%D.dll was not found. & exit /b 1 )
exit /b %errorlevel%
