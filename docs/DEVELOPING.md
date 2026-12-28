# Working on the tester

## The parts

| Folder | What it does |
| --- | --- |
| `src/command` | The `ps5test` command: options, exit codes |
| `src/script` | `script`: reads test files. `runner`: does the steps and decides. `spread`: several tests at once |
| `src/anyps5` | `home`: installs AnyPS5. `app_files`: the app's copy, its PC version, a fresh console. `zipped_app`: apps in ZIP files. `app_session`: the running app, its buttons, pictures and speed |
| `src/console` | The console around the app: the ELF loader, titles, messages, drives, web servers |
| `src/helper` | Runs one helper program ("payload") in a process of its own |
| `src/elf` | Reads PS5 programs, and takes them out of their signed container |
| `src/hardware` | `pc`: this PC next to a PS5, and the lists of processors and graphics cards. `meter`: slows the app down, measures it, and makes the estimate |
| `src/service` | `desk`: what the browser and an AI agent can do, the same for both. `web_ui` and `page.html`: the page and its server. `mcp`: the agents' server. `picker`: the system's window for choosing a folder. `settings`: `settings.json` |
| `src/check` | What can be told about an app without running it |
| `src/report` | The page, `results.json` and `results.txt` |
| `src/base` | Files, text, pictures, sockets, other programs |

Functions return `false` and fill a `std::string *error`. Text is UTF-8 everywhere; use `path_of`
and `text_of` for paths, never `path.string()`.

## The tester's own folder

`%LOCALAPPDATA%\ps5test` on Windows, `~/.local/share/ps5test` on Linux, or `--home`.

```
anyps5-v0.1.6/          the converter and its libraries
apps/<title ID>/
    package/            a copy of the app's folder, brought up to date before a run
    converted/          the PC version, made again when eboot.bin or AnyPS5 changes
    console/            the test console; emptied before every test
    run/                buttons, pictures and frame times of the app that is running
    shader_cache/       kept, so that later starts are quicker
    console-2/ ...      the same three for a second test console, with --at-once
in-use.lock             held while a command works here
settings.json           the settings, for the browser, the command line and agents
reports/<time>-<ID>/    the reports of runs from the browser and by agents
tests/<title ID>/       tests written there, unless the app has another folder for them
live/                   what the app under *Try it out* leaves behind
```

A report is there to be passed on. `hide_this_pc` in `script/runner.cpp` takes the paths on this
PC out of everything a test leaves in it; a new text in `TestResult` has to go through it too.
What else the page shows has names of files and folders only, never the way to them.

The tester deletes a lot, so it makes sure that a folder is its own first. It does not work in a
`--home` that has other things but no `in-use.lock` in it, empties no `console/` without its
marker file, and takes from a report's folder only what a run has put there. `libs` and
`data/homebrew/<title ID>` on the test console are links; they are removed without what they lead
to.

## The app

AnyPS5 is started as a program and talked to through files and environment variables only
(`app_session.cpp`). A press is a line in a file, and it counts as done when AnyPS5's record says
that the app has read it. Do not copy code from AnyPS5: its licence (GPL-2.0-only) does not go
together with ours.

For a new AnyPS5 release:

1. Change `anyps5_release()` in `src/anyps5/home.cpp`: version, file names, sizes, SHA-256.
2. Run the examples in `examples/orion`, or the tests of another app, and look at the pictures.

`--anyps5 <folder>` tries a build of one's own first, without changing anything.

## Like a PS5

`Meter` stops the whole app (`NtSuspendProcess`, or `SIGSTOP`) for a part of every 5 ms. Where the
time of a hold comes out wrong because a timer was late, the next one makes up for it. Do not go
below 5 ms: each hold costs the app about 0.3 ms more than its own length (`kLostByHold`, measured).
The PC's clock is looked at again while the app is held, because it changes with load and heat.

New processors and graphics cards go into the lists in `pc.cpp`: work per clock next to Zen 2, and
speed next to a PS5's graphics. One that is not in a list is called a guess or left out, never
passed over in silence.

## The page and the agents' server

Both call `Desk` and nothing else, so a new ability goes there first. The page is one file without
libraries, built into the program (`texts.cpp`). It puts every text in with `textContent`: names and
log lines come from an app and may hold anything.

The page's address has a random key in it, new at every start, and every request without the key
gets a 404. That keeps other web pages in the same browser, and other people on this PC, from
starting programs through it. Without `--network` it listens on this PC only.

## A release

1. Change `VERSION` in the `Makefile`.
2. `make lint`, `make test`, `make test-windows`, and an app's tests with the real AnyPS5.
3. `make package` puts the ZIP for Windows, the tar.gz for Linux and their SHA-256 into `dist/`. It
   stops when a program has a path of your PC in it.

## Helper programs

The loader gets the bytes of an ELF. `Console::run_helper` starts `ps5test run-helper` with them,
and that process

1. puts the program into memory and ties every function it asks for to one of ours
   (`image.cpp`). One we do not have is no error yet: calling it ends the helper, and the report
   names it;
2. replaces the system calls that the payload SDK puts straight into a program;
3. runs the one part of the SDK's start-up code that can keep a helper from starting: it looks
   the firmware up in a table (`start_up.hpp`);
4. calls `main`, with the console's calling convention (`CONSOLE` in `bsd.hpp`).

Its files are those of the test console. A name that is only right but for its capitals does not
exist there, as on the console.

What needs the console itself is asked of the tester over a local socket, one line each way,
with tabs between the fields (`escape_field`):

| From | Line | Meaning |
| --- | --- | --- |
| helper | `hello <token>` | Which of the tester's helpers this is |
| tester | `welcome` | It is known now; the program may begin |
| helper | `ask <verb> ...` | `front`, `launch`, `notify`, `space`, `take` and `give` (room on a drive), `install`, `uninstall` |
| tester | `answer ...` | The answer to that |
| helper | `note <kind> <text>` | A line for the report |
| tester | `clock <nanoseconds>` | Rest mode: so much time has passed |

Exit codes of the tester's own: 126 the program could not be started or does not know the
firmware, 127 it called a function we do not have, 134 `abort()`, 139 a crash.

### Adding a console function

1. Write it in the file it belongs to (`files.cpp`, `sockets.cpp`, ...) as `CONSOLE <result>
   c_<name>(...)`, with the layouts and numbers of `bsd.hpp`: the console is a FreeBSD, and its
   error numbers, structures and flags are not the PC's.
2. Add it to the table at the end of that file. A plain C function with the same parameters
   needs no code of its own: `Same<...>` in `world.hpp` wraps it.
3. Check it in `tests/helpers/everything.c`, which runs as a helper.

Refuse what a console refuses, with its error number. A function that says yes to everything
makes tests pass that should not.

## Adding a step

1. `script.hpp`: a value in `Act` or `Thing`. `script.cpp`: read the line, and say how to write
   it when it is wrong.
2. `runner.cpp`: do it.
3. `tests/unit/script_test.cpp` (reading, and a line in the table of mistakes),
   `tests/unit/run_test.cpp` (doing), and `docs/TESTS.md`.

## The tester's own tests

`make test` and `make test-windows` need no AnyPS5, no graphics card and no PS5 toolchain.

- The programs in `tests/helpers` are built by clang for the console's kind of system, and run
  in the real helper process.
- The app under test is a stand-in (`tests/unit/fake_app.cpp`). It talks through the same files
  as a program made by AnyPS5. `ps5test run ... --program <PC program>` uses such a stand-in in
  place of the converted app; the option is only for this.
- `make test ONLY=script` runs the tests with "script" in their names.

What they cannot show is AnyPS5 itself. Before a release, run an app's tests as well.
