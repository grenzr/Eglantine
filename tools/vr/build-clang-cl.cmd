@echo off
rem build-clang-cl.cmd <plain|instr|use> <build dir name> [profile.profdata]
rem clang-cl build of the GUI with the VR presenter (Windows builds accept no other compiler).
rem   plain: no profile
rem   instr: counts what runs (-fprofile-generate); the counters go to %EGLANTINE_BUILD_ROOT%\profraw
rem          when the VR control command `profile_dump` is sent
rem   use:   optimises with the given profile. It has to come from a clang-cl build: function names
rem          differ from those of the old MSYS2 builds, so their profiles match nothing.
rem Environment (forward slashes):
rem   EGLANTINE_BUILD_ROOT          where build folders, caches and profiles go
rem   EGLANTINE_OPENXR_INCLUDE_DIR  the OpenXR SDK's include folder
rem   EGLANTINE_LLVM                an LLVM for Windows (23.1.7 here), unpacked
rem   EGLANTINE_QT                  Qt with QML and Charts, for example D:/Qt/6.8.3/msvc2022_64
rem   EGLANTINE_VCVARS              vcvars64.bat of the Visual Studio whose libraries are used
rem   EGLANTINE_CLANG_FLAGS         optional: more compiler flags, such as "-mavx2 -mbmi -mbmi2"
rem   EGLANTINE_JOBS                optional: parallel jobs (16)
setlocal EnableExtensions DisableDelayedExpansion
set "MODE=%~1"
set "BUILD=%EGLANTINE_BUILD_ROOT%/%~2"
if "%~2"=="" echo usage: build-clang-cl.cmd plain^|instr^|use NAME [profile] & exit /b 2
if not defined EGLANTINE_JOBS set "EGLANTINE_JOBS=16"
for %%D in ("%~dp0..\..") do set "SRC=%%~fD"
call "%EGLANTINE_VCVARS%" || exit /b 1
rem LLVM's own folder first: Visual Studio 2022's clang-cl (19) is too old for the libraries.
set "PATH=%EGLANTINE_LLVM:/=\%\bin;%PATH%"
set "CPM_SOURCE_CACHE=%EGLANTINE_BUILD_ROOT%/cpm-clang-cl"
set "FLAGS=%EGLANTINE_CLANG_FLAGS%"
set "LINK_EXTRA="
if "%MODE%"=="instr" (
    set "FLAGS=%FLAGS% -fprofile-generate=%EGLANTINE_BUILD_ROOT%/profraw -DEGLANTINE_PROFILE_DUMP"
    for /d %%R in ("%EGLANTINE_LLVM:/=\%\lib\clang\*") do set "LINK_EXTRA=/LIBPATH:%%~fR\lib\windows"
)
if "%MODE%"=="use" set "FLAGS=%FLAGS% -fprofile-use=%~3 -Wno-backend-plugin -Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date"
rem MSVC takes "" as a quote inside an argument; paths here must have no spaces.
if defined LINK_EXTRA set "LINK_EXTRA=%LINK_EXTRA:\=/%"
echo mode %MODE% flags %FLAGS% link %LINK_EXTRA%
cmake -S "%SRC%" -B "%BUILD%" -G Ninja ^
    -DCMAKE_BUILD_TYPE=Release ^
    "-DCMAKE_C_COMPILER=%EGLANTINE_LLVM%/bin/clang-cl.exe" "-DCMAKE_CXX_COMPILER=%EGLANTINE_LLVM%/bin/clang-cl.exe" ^
    "-DCMAKE_LINKER=%EGLANTINE_LLVM%/bin/lld-link.exe" ^
    "-DCMAKE_C_FLAGS=/DWIN32 /D_WINDOWS %FLAGS%" "-DCMAKE_CXX_FLAGS=/DWIN32 /D_WINDOWS /EHsc %FLAGS%" ^
    "-DCMAKE_EXE_LINKER_FLAGS=%LINK_EXTRA%" ^
    "-DCMAKE_PREFIX_PATH=%EGLANTINE_QT%" "-DQt6_DIR=%EGLANTINE_QT%/lib/cmake/Qt6" ^
    -DBUILD_TESTING=OFF -DYUZU_TESTS=OFF ^
    -DYUZU_CMD=OFF -DYUZU_ROOM=OFF -DYUZU_ROOM_STANDALONE=OFF ^
    -DYUZU_USE_BUNDLED_QT=OFF -DYUZU_USE_BUNDLED_SDL3=ON -DYUZU_USE_BUNDLED_FFMPEG=ON ^
    -DENABLE_QT_TRANSLATION=OFF -DENABLE_UPDATE_CHECKER=OFF -DUSE_DISCORD_PRESENCE=OFF ^
    -DUSE_CCACHE=OFF -DENABLE_WERROR=OFF -DCPMUTIL_ALLOW_UNVERIFIED=ON ^
    "-DEGLANTINE_OPENXR_INCLUDE_DIR=%EGLANTINE_OPENXR_INCLUDE_DIR%" || (echo CONFIGURE FAILED & exit /b 1)
echo configure done %TIME%
cmake --build "%BUILD%" --target yuzu --parallel %EGLANTINE_JOBS% -- -k 0 || (echo BUILD FAILED & exit /b 1)
"%EGLANTINE_QT:/=\%\bin\windeployqt.exe" --release --no-translations --no-compiler-runtime ^
    --qmldir "%SRC%\src\yuzu\qml" "%BUILD:/=\%\bin\eglantine.exe" || (echo DEPLOY FAILED & exit /b 1)
echo build exit 0 %TIME%
