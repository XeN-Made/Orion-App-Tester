# Testing with an AI agent

The tester has a server for the Model Context Protocol (MCP). An AI agent that knows this protocol
can use the tester by itself: run your tests and read why one failed, look at the app's screen and
press its buttons, and write new tests.

## Setting it up

The agent starts the server itself. Give it the program's whole path. The *AI agents* page of
`ps5test ui` has these lines ready to copy, with the path on your PC.

Claude Code:

```
claude mcp add ps5test -- "C:\Tools\ps5test\ps5test.exe" mcp
```

Codex:

```
codex mcp add ps5test -- "C:\Tools\ps5test\ps5test.exe" mcp
```

Programs with a JSON file for this (Cursor, Claude Desktop and others):

```json
{
  "mcpServers": {
    "ps5test": { "command": "C:\\Tools\\ps5test\\ps5test.exe", "args": ["mcp"] }
  }
}
```

An agent that works inside WSL can start the Windows program as well:
`/mnt/c/Tools/ps5test/ps5test.exe`.

## What to ask

- *Test my app in C:\path\to\PPSA12345 with ps5test and tell me what is wrong.*
- *Look around in the app, then write tests for its main screens.*
- *This test fails since my last change. Find out why.*
- *Run the game like a PS5 and tell me whether it would hold 60 frames per second.*

## What the agent can use

| Tool | What it does |
| --- | --- |
| `status` | What is installed, this PC next to a PS5, the apps, the newest reports |
| `install_anyps5` | Downloads and installs AnyPS5 |
| `test_language` | The guide to test files |
| `check_app` | Looks at the app's folder without running it |
| `safety_check` | Reads its programs for what could harm a console, without running them, and says for which firmwares they were made |
| `list_tests`, `write_test` | The app's tests |
| `run_tests`, `run_status`, `stop_run` | Runs tests, on this PC's hardware or like a PS5 |
| `report_file` | A file of a report: a log, the timeline, or a picture |
| `app_start`, `app_do`, `app_look`, `app_log`, `app_stop` | Uses the app live: steps of the test language, and what is on the screen after them |

The settings, the apps and the reports are the same as in the browser, so you can open there what
the agent has run.

## Without MCP

An agent that only has a command line can use `ps5test run` as you do. It ends with 0, 1 or 2 (all
passed, something failed, could not run). `ps5test-report/results.txt` is short and made for reading,
`results.json` has everything.

## Good to know

- The app runs on your PC with your rights, and so does whatever an agent builds and tests.
- The tester never connects to a console.
- What an app prints ends up in front of the agent. With an app you do not trust, read what the
  agent wants to do before you allow it.
