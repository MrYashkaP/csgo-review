skeet-current

One folder: source, build script, launcher.

  build.cmd, build.ps1  configure, build, run every test suite, validate the DLL,
                     compile Launch.exe. Replaces bin\ only if all of it passes.
                     -Clean rebuilds from scratch. -ToolchainRoot <llvm-mingw>
                     if the toolchain is not in ..\work\llvm-mingw\.
  Launch.exe         restart CS:GO first, then run this. Loads bin\skeet_client.dll.
                     Launch.exe -Check validates the DLL without touching the game.
  bin\BUILD.json     what is in the current build: date, hashes, tests, source fingerprint.
  out\bin-previous\  the build before the current one.
  out\logs\          one log per build.
  source\            the only source tree. Edit here.
  tools\             loader, launcher script, prerequisite bootstrap.
  ORIGIN.txt         where each part was copied from.

The loader refuses to load this DLL into a game that already has a
skeet_client.dll from another folder. Restart the game when switching.
