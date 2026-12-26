# PS5 App Tester

`ps5test` tests PS5 homebrew apps on a PC. You write down what the app should do. The tester
runs the app, presses its buttons, plays the rest of the console, and writes a report that says
what passed, what failed and why, with pictures.

A test looks like this:

```
test Plays a game and comes back
game PPSA90001 Blue Harbor
start
press cross
expect game PPSA90001 within 20s
expect closed
wait 2s
close game
expect app
wait 3s
picture back in the library
```

The app is the same folder you copy to a console. It needs no changes, and the tests need no
console.

## What you need

- Windows 10 or 11 (64-bit; tried on Windows 11), and a graphics card with a current driver that
  has Vulkan.
- Your app's folder, the one that goes into `/data/homebrew` on a console: `eboot.bin`,
  `sce_sys` and the rest.
- [AnyPS5](https://github.com/boykopovar/AnyPS5) v0.1.6, a program of its own that turns PS5
  apps into PC programs. The tester installs it in the first step below.
- `ps5test.exe`: see [Building](#building).

## Getting started

In PowerShell, write `.\ps5test` while you are in the program's folder, or add that folder to
your PATH.

1. Install AnyPS5 for the tester. This fetches two files from AnyPS5's release page (136 MB),
   checks that they are the published ones, and unpacks them into `%LOCALAPPDATA%\ps5test`
   (400 MB). If you have the two files already, use `ps5test setup --from <folder>`.

   ```powershell
   ps5test setup --download
   ```

2. Write a first test and save it as `first.ps5test`:

   ```
   test Starts and shows something
   start
   wait 2s
   picture start
   ```

3. Run it:

   ```powershell
   ps5test run C:\path\to\PPSA12345 first.ps5test
   ```

4. Open `ps5test-report\index.html`.

The first run takes longer because the app is converted. Later runs use that again until
`eboot.bin` changes.

[docs/TESTS.md](docs/TESTS.md) has everything a test can do and expect.
[examples/orion](examples/orion) has the tests of a real app, ORION Media Center.

## Commands

| Command | What it does |
| --- | --- |
| `ps5test run <app folder> <tests>...` | Runs test files, or every `*.ps5test` file in a folder |
| `ps5test check <app folder>` | Looks for things a console would not accept, without running the app |
| `ps5test open <app folder> [test file]` | Opens the app for you to try by hand, with sound and controller, on a console set up by the first test in the file |
| `ps5test setup` | Installs AnyPS5, or says what is missing |

`ps5test --help` lists the options.

The exit code is 0 when everything passed, 1 when something failed and 2 when the tests could
not run, so a build script can use it. `results.json` in the report's folder has the same
results as the page, for other programs.

`run` also does what `check` does. A **problem** (an unsigned `eboot.bin`, for example) fails the
run, whatever the tests say. Warnings and notes do not.

### What `check` looks for

- An `eboot.bin` that is not signed or cannot be read, or that has a part where a console does
  not want it (the console then says 0x80aa001a)
- Functions from a library that a console does not load for an app
- Functions that a console answers differently: `readdir`, `statfs`, `chmod`, and `exit()` as the
  only way out
- `param.json`: the title ID, the content ID, the version, the name
- `icon0.png` that is not 512 x 512, `pic0.dds` without `pic1.dds`, `snd0.at9` over 2 MiB
- Helper programs that cannot run in the tester, or that use functions it does not have

## What plays the console

AnyPS5 stands in for the system libraries the app calls: graphics, sound, controller, files.
The tester stands in for the rest of a jailbroken console:

- **Helper programs (payloads).** The ELF loader on port 9021 takes them and runs them for
  real, each in a process of its own, with the console functions they use. When one crashes, the
  report says in which of its functions, and what it did there.
- **Games.** Stand-ins with a title ID, a name and an icon. They can be started, are then in
  front, and are closed by "the player".
- **Messages** that helpers show in the corner of the screen.
- **Drives** with a size and free space, plugged in and unplugged during a test.
- **Web servers.** The test says what they answer, how late, or with which error, and can check
  what the app asked for.
- **Rest mode**, after which helpers find that hours have passed.

Every test starts on a console as good as new. Nothing is left from the test before.

## What a pass does not tell you

A pass means that the app does what its tests say, on a PC, with stand-ins around it. Before a
release, check these on a console:

- Speed and memory use. A frame rate from a PC says nothing about a console.
- What a console refuses an app: its sandbox, its rights, its limits. `check` knows some of
  these rules, not all.
- Installing packages, and starting real games.
- Sound by ear, vibration, and how the controller feels.

## Good to know

- The app's window opens for every test. It is muted, and only the test presses its buttons.
  (A controller connected to the PC should be ignored too; that has not been tried yet.)
- Windows may ask whether `app.exe` may be reached from the network. That is your app opening a
  port. The tests do not need it, so *Cancel* is fine. Windows asks once for each app.
- The app uses the PC's internet connection like any other program. If yours looks for updates
  or downloads pictures, give it settings in the test that turn that off, as
  [examples/orion/console.txt](examples/orion/console.txt) does.
- One run at a time: the console's ELF loader has a fixed port. A second run says so and stops.
- Your app's folder is only read. The tests work on a copy.
- The app and its helpers are real programs that run on your PC with your rights. The tester
  stands in for a console; it does not lock them in. Test only what you trust.

## Linux and macOS

On Linux the tester builds and passes its own tests, and `setup` installs AnyPS5's Linux
version. Testing an app there has not been tried yet.

macOS is not supported: AnyPS5 makes programs for Windows and Linux only.

## Building

On Linux, or on Windows in WSL, with clang, lld and make:

```bash
make                # build/linux/ps5test, and build/windows/ps5test.exe where possible
make test           # the tester's own tests, with sanitizers
make test-windows   # the same tests as a Windows program (in WSL)
make lint           # format and static analysis (clang-format-18, clang-tidy-18)
```

The Windows program is built from WSL with clang. It needs the headers and libraries of a Visual
Studio with *Desktop development with C++* installed on the Windows side; the Makefile finds
them.

[docs/DEVELOPING.md](docs/DEVELOPING.md) explains how the tester works inside.

## Licence

GPL-3.0-or-later, see [LICENSE](LICENSE). AnyPS5 is a separate program under GPL-2.0-only. It is
not part of this project; the tester only starts it. See
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
