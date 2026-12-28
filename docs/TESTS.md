# Writing tests

A test file is plain text with one step a line. Its name ends in `.ps5test`.

```
# Lines above the first test are done at the beginning of every test.
game PPSA90001 Blue Harbor
drive /mnt/usb0 64GB free 20GB

test Shows the library
start
wait 2s
picture library

test Starts a game
start
press right, cross
expect game PPSA90001 within 20s
```

Run it with `ps5test run <app folder> <file>`. A file is read whole before anything runs. If
something in it is wrong, `ps5test` says what and in which line, and runs nothing.

## How a test goes

- Each test gets a console of its own. The app is installed, and nothing else has happened yet.
- The steps are done one after the other. The first one that fails ends the test; the rest are
  skipped, and the next test begins.
- A crash of the app or of a helper program fails the test at once, whatever step it is at.
- At the end of a test the app and its helpers are ended.

## The file

| Line | Meaning |
| --- | --- |
| `test <name>` | A test begins. It goes to the next `test` or to the end of the file. |
| `# ...` | A comment, on a line of its own. |
| `include <file>` | The lines of another file, found beside this one. |
| `${name}` | A value given on the command line with `--define name=value`. `${app}` is the app's folder, `${version}` the version in its `param.json`, and `${address}` the test console's address on this PC. |
| `define <name> <value>` | What `${name}` stands for in the lines below, when the command line does not say it. |

Times are written `500ms`, `2s`, `1.5s`, `3m` or `8h`. Sizes are written `12 bytes`, `300MB`,
`64GB` or `1.5TB`, in the units drives are sold in (1 GB is 1,000,000,000 bytes).

Paths on the console begin with `/`. The ones used most:

| Path | What is there |
| --- | --- |
| `/app0` | The app's folder. The app is also at `/data/homebrew/<title ID>`. |
| `/data` | The console's own drive |
| `/download0` | The app's own storage |
| `/mnt/usb0` to `/mnt/usb7`, `/mnt/ext0`, `/mnt/ext1` | The places for drives. They are always there, and empty until a test plugs one in. |
| `/user/app`, `/user/appmeta` | Installed titles, and what the home screen shows of them |

## What the console is like

These lines belong before the first `start` or `send`.

| Line | Meaning | Without it |
| --- | --- | --- |
| `loader off` | No ELF loader runs. | `loader on` |
| `firmware 9.60` | The console's version. A helper built with a payload SDK that does not know it yet does not start, as on a console. | `firmware 10.01` |
| `network open` | Servers that helpers start can be reached from other devices. | `network closed`: only from this PC |
| `set <VARIABLE> <value>` | An environment variable for AnyPS5. Its guide lists them. | |
| `alone` | No other test runs at the same time, see [Several tests at once](#several-tests-at-once). | |

## Preparing the console

These can also be used later, while the app runs.

| Step | Meaning |
| --- | --- |
| `copy <file or folder> to <path>` | Copies from the PC. The file is looked for beside the test. As over FTP, the copy is new: its time is that of the step. |
| `write <path> <text>` | Writes a file with one line in it. For more, see below. |
| `size <path> <size>` | Makes a file this large, for example `size /data/film.mkv 1.5GB`. It holds zeros and takes no room on the PC, so games and downloads can have their real size. A file that is there already keeps its beginning. |
| `remove <path>` | Removes a file or a folder. |
| `drive <path> <size> [free <size>]` | Plugs in a drive. `drive /data 825GB free 5GB` changes the console's own. What helpers write takes room there, and with `free 20 bytes` they soon find it full. What the app writes itself is not counted. |
| `unplug <path>` | Pulls it out, and everything on it is gone at once. Its empty folder stays, as on a console, but here an app can still write into it. |
| `game <title ID> <name>` | Installs a stand-in game with a name and an icon. |
| `listen <port>` | Something answers on this port, in place of another program's server. It takes connections and says nothing. |
| `serve <port> <address> <text>` | A web server on this port gives this answer. For more, see below. |

For a file with several lines, indent them below `write`. The indentation they share is not part
of the file. The path may then have spaces in it:

```
write /data/myapp/settings.json
    {
      "language": "en",
      "check_updates": false
    }
```

### A web server for the app

An app that asks a server for something can be tested without that server. Give it the address
`http://${address}:8080` and say what is answered there:

```
serve 8080 /version 1.2
serve 8080 /games
    [{"name": "Dune", "file": "dune.bin"}]
serve 8080 /files/dune.bin from files/game.bin
serve 8080 /scores error 503
serve 8080 /news after 5s Nothing new
```

- The address is the beginning of what is asked for: `/games` also answers `/games?page=2`. When
  several fit, the longest counts. For everything else the answer is 404.
- In place of the text, `from <file>` gives a file beside the test and `error <code>` an error, with
  a text behind it if you like.
- `after <time>` lets the app wait that long.
- Another `serve` for the same address changes the answer, also while the app runs.
- `expect request 8080 /games` waits until the app has asked for it. The timeline in the report has
  every request with its answer.

It is plain HTTP, and only this PC can reach it.

## Using the app

| Step | Meaning |
| --- | --- |
| `start [within <time>]` | Starts the app and waits for its first picture, at most 2 minutes. |
| `wait <time>` | Waits. |
| `press <button>` | Presses a button and waits until the app has read it. |
| `press down, down, cross` | Several, one after the other |
| `press l1+r1` | Several at once |
| `press right 5 times` | The same again and again |
| `hold <button> <time>` | Holds a button, at most 5 seconds. An app that adds up the time of its frames counts less on a busy PC, so hold for twice as long as it asks for. |
| `stick <left or right> <direction> <time>` | Pushes a stick all the way: `up`, `down`, `left`, `right`, or two together as in `up-left`. |
| `picture <name>` | Takes a picture for the report. Fails if it is one colour from edge to edge. |
| `picture <name> like <file>` | The same, and compares it with a picture beside the test. |
| `close game` | The player closes the game that is in front. |
| `close app` | The player closes the app. Another `start` opens it again. |
| `send <helper>` | Sends a program to the ELF loader, as from a PC: a path on the console, or a file beside the test. |
| `rest <time>` | Rest mode. Helpers find that this much time has passed. The app is not told. |

The buttons are `cross`, `circle`, `square`, `triangle`, `up`, `down`, `left`, `right`, `l1`,
`r1`, `l2`, `r2`, `l3`, `r3`, `options`, `touchpad`, `touch-left` and `touch-right`.

### Pictures to compare with

`picture library like wanted/library.png` fails when more than 5 % of the picture differs. Write
`within 12%` behind it for another limit. To take the pictures of this run as the right ones, run
once with `--accept`, and look at them before you keep them. Pictures from another graphics card
are close, but seldom the same to the last point.

## What to expect

| Step | It is so when |
| --- | --- |
| `expect file <path>` | the file or folder is there |
| `expect file <path> contains <text>` | the text is somewhere in the file |
| `expect file <path> is <text>` | the file has just this text |
| `expect file <path> has fewer than <n> lines` | the file is shorter than that |
| `expect file <path> is smaller than <size>` | the file is smaller (or `is larger than`) |
| `expect helper <file name>` | this helper program was sent to the loader |
| `expect helper <file name> ends` | it has ended with exit code 0 (`ends with code <n>` for another) |
| `expect message <text>` | a helper has shown a message with this text in it |
| `expect game <title ID>` | this game is in front; without a title ID, any game |
| `expect game <title ID> with <text>` | and it was started with an argument that has this text in it |
| `expect log <text>` | the app has printed this |
| `expect request <port> <address>` | the app, or a helper, has asked the test's web server for this. With `once` at the end it may have asked only once. |
| `expect app` | the app is running and has shown a picture |
| `expect closed` | the app has closed itself |
| `expect speed <n> [for <time>]` | the app shows at least this many pictures a second, for 5 seconds. [HARDWARE.md](HARDWARE.md) says what that means for a console. |

**`within <time>`** at the end says how long it may take. The usual limit is 10 seconds, and a
minute for `expect app` and `expect closed`. A step goes on as soon as it is so, so a longer
limit costs nothing.

**`expect no ...`** is the opposite. `expect no message Error` says that there has been none so
far. `expect no message Error for 5s` also watches for that long. `expect no file <path>` waits
until the file is gone.

Tabs and several spaces count as one space when texts in files are compared.

Helper programs are known by the name their file has in the app's folder. `expect message` sees
what helpers show. A message that the app itself asks the console for goes to AnyPS5.

## When a test fails

The report shows the step, what was seen instead, and a picture of the screen at that moment.
The test's folder beside the page has more:

| File | What it is |
| --- | --- |
| `app-1.log`, `app-2.log` | What the app printed, a file for each start |
| `app-1-anyps5.json` | AnyPS5's account of that start, if the app ended by itself |
| `helper-1-<name>.elf`, `.log` | A helper as the loader got it, and what it printed |
| `timeline.txt` | Everything that happened, with its time |
| `console/` | The files on the console after the test (only when it failed, and only smaller ones) |

In the report and in these logs, `<ps5test>` is the tester's folder on your PC and `~` is your own,
so your user name is not in what you pass on. Your version of Windows, the processor and the
graphics card are named.

The report may also list "Functions the app called and AnyPS5 does not have". That is no mistake
in your app: this version of AnyPS5 cannot do them yet, and what the app does after such a call
may be different on a console.

To find out more, `ps5test open <app folder> <test file>` sets the console up with the lines
before the first `start` and leaves the app to you.

## Several tests at once

`ps5test run <app folder> <tests> --at-once 3` runs three tests at the same time, each on a test
console of its own. A long run takes less than half the time then, if the PC keeps up. Three is a
good start; with too many, tests fail because the app is slow. Each further console needs room for a
copy of the app in the tester's folder.

Every test console has an address of its own on the PC, so that all of them can use the same ports.
The first is `127.0.0.1`, the second `127.0.0.2`, and so on. In a test, `${address}` is that of the
console it runs on:

```
serve 8080 /version 1.2
write /data/myapp/server.txt http://${address}:8080
```

**What the app needs.** An app that talks to its own console, to the ELF loader for example, has
`127.0.0.1` built in. From the second test console it would reach the first one. Give the app a way
to be told another address, such as a line in a file that only your tests write. Helper programs
need nothing of the kind: for them `127.0.0.1` is always the console they run on.

**What the tests need.** Nothing, mostly:

- A test with `127.0.0.1` or `localhost` written in it always gets the first console.
- With `--hardware ps5` tests always run one after the other.
- A test with `expect speed` or `network open` runs alone, after the others. So does every test
  that says `alone`.
- The results are in the order of the files, whichever test ended first.

## Habits that help

- Give the app its settings with `copy` or `write`, so that a test does not depend on the first
  start's questions.
- Do not let a test depend on your network. The app reaches the PC's real one, and what it finds
  there changes from one hour to the next. `serve` stands in for a web server.
- Wait for something with `expect ... within` rather than with `wait`. It is faster and does not
  break on a slow PC.
- One thing for each test. Tests do not share anything, so any of them can be run alone:
  `--only <part of its name>`.
- To check a fix, write the test first and see it fail.
