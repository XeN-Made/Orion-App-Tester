# Testing like a PS5

`--hardware ps5`, `ps5-slim` or `ps5-pro`, or *Like a PS5* and a model in the browser, makes the PC behave more like a PS5 and
estimates how the app would run on one. It is for finding out early whether a port or a recompiled
game has a chance, and what holds it back. **It is an estimate. Nothing on a PC is exactly a PS5,
so measure on a console before you promise anybody a frame rate.**

## The models

| `--hardware` | Which | Processor | Graphics | Memory for a game |
| --- | --- | --- | --- | --- |
| `ps5` | The first PS5, with or without a disc drive | 8 cores, 3.5 GHz | 1 | about 12.5 GB |
| `ps5-slim` | The Slim. It is as fast as the first one, so the estimate is the same. | 8 cores, 3.5 GHz | 1 | about 12.5 GB |
| `ps5-pro` | The PS5 Pro | 8 cores, 3.85 GHz | about 1.45 times as fast | about 13.7 GB |

For the Pro these are its best figures. Its processor is said to reach 3.85 GHz only in a mode that
a game asks for, and a game that was not made for the Pro does not use all of its graphics. An app
that does neither runs there much as on the other two, so test it as `ps5`.

## What is done

| Part of a PS5 | On the PC |
| --- | --- |
| 8 cores, 16 threads | The app gets eight cores and no more: the fastest ones. |
| Zen 2 at the model's clock | A faster core is slowed down for real. The app is stopped for a part of every few milliseconds, so that it gets done what a PS5's core would. The PC's clock is measured, also while the app runs. |
| Graphics | A PC's graphics card cannot be slowed down. The tester measures how busy it is with the app and works out how long a PS5 would need, from a list of cards. |
| Memory | The app's memory is measured and compared. It is not limited. |
| SSD, memory speed, the PS5's special hardware | Not imitated. |

One test runs at a time, so that tests do not take speed from each other.

## What the report says

For each test: pictures a second, the slowest second, how busy the busiest thread and the graphics
card were, and the memory. Below it is the estimate, which goes by what one picture costs:

| What a PS5 would need for a picture | The estimate |
| --- | --- |
| up to 12 ms | Likely 60 frames per second |
| up to 22 ms | Near the limit for 60 |
| up to 26 ms | Likely 30, not 60 |
| up to 42 ms | Near the limit for 30 |
| more | Likely below 30 |

At 60 frames per second there are 16.7 ms for a picture. The steps leave room on both sides,
because the figure can be off by a third.

An estimate never fails a test. To make a slow app fail, write `expect speed 30 for 10s`.

## What the PC needs

A PC with at least eight cores, each as fast as a PS5's, and a graphics card like a Radeon RX 6700
or better (for the Pro, about one and a half times that). With less, the run still works and the report says which part was too weak: a real PS5
may then do better than the estimate.

`ps5test ui` shows how this PC compares, under *Settings*. The speed of a core is the measured clock
times a factor for the kind of processor; the speed of the graphics comes from a list. Both can be
about 20 % off. If you know better, for example from measuring the same scene on a console, set
the two speeds there, next to the first PS5; the tester works out the rest for the Pro.

## Where it is wrong

- AnyPS5 translates the app's graphics calls and shaders. That costs time a console does not
  need, and the app can wait for things there that it would not wait for on a console.
- An app that uses the PS5's memory or SSD to the limit looks better than it is.
- The time in a scene is what counts. Measure where the app has the most to do: a menu says
  nothing about the game. [examples/basics/speed.ps5test](../examples/basics/speed.ps5test) is a
  start.
- A laptop on its battery, or with something else running, gives lower figures.
