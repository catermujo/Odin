# Odin upstream rebase on Windows

Use the rebased Odin fork at `cd2cde55fd7` or a later revision on the same branch. Open a PowerShell session with the Visual Studio x64 build tools.

From the monorepo root, build the compiler and check VIZZA.

```powershell
./tool.bat vendor build odin
./tool.bat check vizza -profile dev
```

From `vendor/odin`, run the Windows tests.

```powershell
./odin.exe test tests/core/os -all-packages -define:ODIN_TEST_FANCY=false
./odin.exe test tests/core/thread -all-packages -define:ODIN_TEST_FANCY=false
python tests/windows_command_line.py
python tests/windows_testing_exceptions.py -odin ./odin.exe -output "$env:TEMP/odin-rebase-exceptions"
```

All commands must exit with code zero. The OS tests cover long paths, directory enumeration, and replacement of files with open readers. The exception tests must report uncaught faults and let foreign handlers catch their own exceptions. A crash, a hang, or a failed test indicates a regression.
