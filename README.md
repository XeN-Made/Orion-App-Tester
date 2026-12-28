# ORION App Tester

ORION App Tester (`ps5test`) tests PS5 homebrew apps on a PC. You write down what the app should do. The tester
runs the app, presses its buttons, plays the rest of the console, and writes a report that says
what passed, what failed and why, with pictures.

It can also read an app you got from somebody else, without starting it, and say what that app
[could do to your console](#is-an-app-safe).

![The page of the tester, with an app chosen and the PS5 models to test it like](docs/pictures/test-an-app.png)

It was mostly made to test [ORION Media Center](https://github.com/XeN-Made/Orion-Media-Center), a
launcher for the PS5, much faster than with a console alone. It is published in case it is of use to
other developers.

Questions, ideas and bug reports: the [ORION Discord](https://discord.gg/SS7N7ukzQv).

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

You can use it in your browser, on the command line, or let an
[AI agent](docs/AI_AGENTS.md) use it. It can also run the app [like a PS5](docs/HARDWARE.md): with
the processor slowed to a PS5's speed, and an estimate of how the app would do on a real one.

## Why not just use a console?

You still need one. A console is the only place that shows how your app really runs, and nothing
should be released without having run there. The tester is for all the times in between:

- **After every change.** Building, copying and starting on a console shows that the app opens. The
  tester goes through every screen you wrote a test for, the same way each time, and says which one
  broke.
- **What is hard to arrange on a console:** a full drive, a drive pulled out in the middle of a copy,
  a server that answers with an error, another firmware, a console with nothing on it yet.
- **When something goes wrong:** a picture of the moment, the app's log, what its helpers did, and in
  which function one of them crashed. And no console to restart after a crash.
- **Without a console:** for people who help with your app and have none, and for AI agents, which
  should not be let loose on one.

If your app is small and you try all of it by hand in a minute, a console is enough.

You do not develop apps? Then *Is it safe?* may still be for you. Before an app from a forum or a
chat goes onto your PS5, the tester reads its programs on your PC and says in plain words whether it
goes near the internal storage, the system's files or the kernel, what it has inside, which web
addresses are in it, and which firmwares it was made for. See [below](#is-an-app-safe).

## Getting started

1. Get the ZIP from the [latest release](https://github.com/XeN-Made/Orion-App-Tester/releases/latest),
   unpack it into a folder of its own and double-click `ps5test.exe`. A small window opens, and the
   tester opens in your browser. (The program is not signed, so Windows may say that it protected
   your PC: *More info*, then *Run anyway*.)
2. *Download and install* fetches [AnyPS5](https://github.com/boykopovar/AnyPS5), the program that
   turns PS5 apps into PC programs, from its own release page (136 MB, 400 MB on the drive).
3. *Add a folder* takes your app's folder, the one that goes into `/data/homebrew` on a console, with
   `eboot.bin` and `sce_sys` in it. *Add a ZIP* takes the ZIP file an app came in, as long as it has
   no password.
4. *Quick test* starts the app, keeps it running and presses some buttons. The first time takes
   longer, because the app is converted.

For *Is it safe?* and *Check the package* you can leave out step 2.

Then use the app under *Try it out*, make a test of what you did there, and run it whenever you have
changed something.

You need Windows 10 or 11 (64-bit; tried on Windows 11), a processor with AVX2, and a graphics card
with a current driver that has Vulkan. For Linux, see [below](#linux-and-macos).

## In the browser

| Page | What it is for |
| --- | --- |
| Test an app | Runs its tests, checks its package, says whether it could harm a console, and shows the results |
| Try it out | The running app with its picture, a controller to click on, and single steps to try |
| Write tests | The app's test files. Mistakes are shown while you type. |
| Reports | The last 30 runs, with pictures and logs |
| Settings | Also for the command line and for agents, with how this PC compares with a PS5 |
| AI agents | What to copy into your agent's settings |

![The running app beside a controller to click on](docs/pictures/try-it-out.png)

The page comes from the tester on your own PC and is not on the internet. With
`ps5test ui --network` other computers in your network can use it too, for example a Mac: the tests
then run on the PC with the tester. Whoever has the address can run programs on that PC, so give it
to nobody else, and only do this in a network you trust.

## On the command line

In PowerShell, write `.\ps5test` while you are in the program's folder, or add that folder to your
PATH.

```powershell
ps5test setup --download
ps5test run C:\path\to\PPSA12345 first.ps5test
```

| Command | What it does |
| --- | --- |
| `ps5test ui` | The tester in your browser |
| `ps5test run <app folder> [tests]...` | Runs test files, or every `*.ps5test` file in a folder. Without any: the quick test |
| `ps5test check <app folder>` | Looks for things a console would not accept, without running the app |
| `ps5test safety <app folder>` | Looks for what could harm a console, without running the app. Needs no AnyPS5 |
| `ps5test open <app folder> [test file]` | Opens the app for you to try by hand, with sound and controller, on a console set up by the first test in the file |
| `ps5test setup` | Installs AnyPS5, or says what is missing. `--from <folder>` takes the two files of its release from there |
| `ps5test mcp` | The server for AI agents, which start it themselves |

Where it says app folder, a ZIP file with that folder in it does as well. It is unpacked into the
tester's own folder.

`ps5test --help` lists the options. `--hardware ps5` runs the tests like a
PS5, `ps5-slim` and `ps5-pro` like those models.

The report is in `ps5test-report\index.html`. The exit code is 0 when everything passed, 1 when
something failed and 2 when the tests could not run, so a build script can use it. `results.json` in
the report's folder has the same results as the page, for other programs.

![A report: every step of a test, and the pictures it took](docs/pictures/report.png)

[docs/TESTS.md](docs/TESTS.md) has everything a test can do and expect.
[examples/basics](examples/basics) has tests to begin with. The project's repository also has the
tests of a real app, ORION Media Center, in `examples/orion`.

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

### Is an app safe?

`ps5test safety`, or *Is it safe?* in the browser, is for apps from people you do not know. It reads
every program in the app's folder, those with another kind of file's name and those inside other
programs too, and starts none of them. Every report of a run has the same section.

![What the tester says about an app that was made to look bad](docs/pictures/is-it-safe.png)

| Result | What it means |
| --- | --- |
| Could damage a console | It names the internal storage as a device, loads code into the kernel, or mounts drives and names the system's folders. Those can leave a console unable to start |
| Reaches deep into the system | It changes its rights, reads or writes the kernel's memory, reaches into other programs, installs packages, or restarts the console. Many good helpers do some of this. A mistake there, or a firmware it was not made for, is a kernel panic |
| Nothing risky was found | It seems to do only what every app may |

The payload SDK leaves functions such as `reboot` in every helper, used or not, so the tester follows
the calls from `main()` on and counts only what they lead to. A program whose names were taken out
(stripped) cannot be read like that, and the report says so.

**This is no proof, and the tester is no sandbox.** Somebody who means harm can hide it, and nobody
can know in advance whether a console will crash. An app that runs in the tester runs on your PC with
your rights: look first, and do not run what you do not trust.

### Which firmware does it need?

The same look says which firmwares the app's files were made for:

- The app's program names the SDK it was made with. A console with an older firmware usually refuses
  it, unless somebody has changed (backported) it.
- A helper made with the payload SDK has a list of the firmwares it knows in its start-up code, and
  ends at once on any other. The tester reads that list.

Whether everything in the app works on your firmware, only a console with it can show. Many files say
nothing about it, and then the tester says that.

## What plays the console

AnyPS5 stands in for the system libraries the app calls: graphics, sound, controller, files.
The tester stands in for the rest of a jailbroken console:

- **Helper programs (payloads).** The ELF loader on port 9021 takes them and runs them for
  real, each in a process of its own, with the console functions they use. When one crashes, the
  report says in which of its functions, and what it did there. A test can also say which
  firmware the console has. A helper whose payload SDK is older than that ends before its
  `main()`, as on a console, and the report says so.
- **Games.** Stand-ins with a title ID, a name and an icon. They can be started, are then in
  front, and are closed by "the player".
- **Messages** that helpers show in the corner of the screen.
- **Drives** with a size and free space, plugged in and unplugged during a test. Helpers find
  them full once they have written that much.
- **Web servers.** The test says what they answer, how late, or with which error, and can check
  what the app asked for.
- **Rest mode**, after which helpers find that hours have passed.

Every test starts on a console as good as new. Nothing is left from the test before.

## What a pass does not tell you

A pass means that the app does what its tests say, on a PC, with stand-ins around it. Before a
release, check these on a console:

- Speed and memory use. `--hardware ps5` gives an estimate, and [docs/HARDWARE.md](docs/HARDWARE.md)
  says what it is worth. An ordinary run says nothing about a console's speed.
- What a console refuses an app: its sandbox, its rights, its limits. `check` knows some of
  these rules, not all.
- Installing packages, and starting real games.
- Sound by ear, vibration, and how the controller feels.

## Good to know

- The app's window opens for every test. It is muted, and only the test presses its buttons.
  (A controller connected to the PC should be ignored too; that has not been tried yet.)
- Windows may ask whether `app.exe` may be reached from the network. That is your app opening a
  port. The tests do not need it, so *Cancel* is fine. Windows asks once for each app, and with
  `--at-once` once for each test console.
- The app uses the PC's internet connection like any other program. If yours looks for updates
  or downloads pictures, give it settings in the test that turn that off, as
  `examples/orion/console.txt` in the project's repository does.
- The tester plays web servers, not network drives (SMB). An app that reads one can use a real
  server on your PC. Windows keeps port 445 for itself, so give the server another port.
- One run at a time: the console's ELF loader has a fixed port. A second run says so and stops.
  Within a run, `--at-once 3` does three tests at the same time, on three test consoles.
  [docs/TESTS.md](docs/TESTS.md#several-tests-at-once) says what an app needs for that.
- Windows takes a path of up to 259 characters, the tester's own folder included. A test with
  deeper folders than that needs a shorter one, such as `--home C:\ps5test`.
- Your app's folder is only read. The tests work on a copy.
- The app and its helpers are real programs that run on your PC with your rights. The tester
  stands in for a console; it does not lock them in. Test only what you trust.

## Linux and macOS

The tester has a Linux version (x86-64, glibc 2.35 or newer, such as Ubuntu 22.04 or Debian 12). It
passes its own tests and `check` and `safety` work, and `setup` installs AnyPS5's Linux version.
Unpack the `tar.gz` and start `./ps5test ui`. The system's own window for choosing a folder opens
where `zenity` or `kdialog` is installed; otherwise the page has a list. **Testing an app there has not
been tried yet**, so please say how it goes.

There is no macOS version: AnyPS5, which runs the apps, has none. A Mac can use the page of a tester
on another PC, see [above](#in-the-browser).

## Questions and bugs

Ask on the [ORION Discord](https://discord.gg/SS7N7ukzQv), which is also the place for ORION App Tester, or open an
[issue](https://github.com/XeN-Made/Orion-App-Tester/issues) here. For a bug, say which app and which
version of the tester, and on which system. The report's folder (`ps5test-report`) helps a lot. Look
through it first: it can name folders on your PC, and with them your user name.

## Building

On Linux, or on Windows in WSL, with clang, lld and make:

```bash
make                # build/linux/ps5test, and build/windows/ps5test.exe where possible
make test           # the tester's own tests, with sanitizers
make test-windows   # the same tests as a Windows program (in WSL)
make lint           # format and static analysis (clang-format-18, clang-tidy-18)
make package        # the downloads, in dist/
```

The Windows program is built from WSL with clang. It needs the headers and libraries of a Visual
Studio with *Desktop development with C++* installed on the Windows side; the Makefile finds
them.

`docs/DEVELOPING.md` in the repository explains how the tester works inside.

## Licence

GPL-3.0-or-later, see [LICENSE](LICENSE). AnyPS5 is a separate program under GPL-2.0-only. It is
not part of this project; the tester only starts it. See
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
