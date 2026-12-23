# callcentre-sim

Plays a call centre event by event and answers the questions a manager would ask: how long do people wait, how many give up, how busy is each agent, and how many agents does each hour need? C++20 with no libraries.

It grew out of a simulation assignment at KCA University about event scheduling: keep a list of future events, jump the clock to the next one, and keep totals along the way, for two agents who don't work at the same speed. That method is the core here. The call centres in `scenarios/` are made up.

## Try it

You need CMake and a C++20 compiler (GCC 11, Clang 14 or Visual Studio 2022, or later).

```bash
cmake -S . -B build
cmake --build build
build/callcentre staff scenarios/contact-centre.ini
```

```text
To answer 80.0% within 20 s in every hour

from   calls  formula  needed  in time
07:00   60.2        7       6    84.6%
08:00  140.3       13      12    87.0%
09:00  258.5       22      19    80.5%
10:00  319.2       26      24    84.5%
...
192.0 agent hours. The formula's numbers would have reached the target too.
```

`formula` is Erlang C, which call centres have planned with for a century. It assumes that nobody ever hangs up. Here callers do, after three minutes on average, and every one who gives up makes the queue shorter for the rest. The formula asks for 212 agent hours, which is 20 more than this day needs.

## The three commands

**`table`** plays one day and prints a row for each event. With fixed times, as in `scenarios/by-hand.ini`, you can follow it on paper:

```text
event        clock  waiting  busy  answered  waited  queue area  busy time    next events
call 1        2.00        0     1         1    0.00        0.00       0.00    call 2 3.00, Quick done 5.00
call 2        3.00        0     2         2    0.00        0.00       1.00    call 3 4.00, Quick done 5.00, Steady done 7.00
call 3        4.00        1     2         2    0.00        0.00       3.00    Quick done 5.00, Steady done 7.00, call 4 8.00
Quick done    5.00        0     2         3    1.00        1.00       5.00    Steady done 7.00, call 4 8.00, Quick done 9.00
```

**`run`** plays 200 days and gives each average with how far off it may be:

```text
Answered within 30 s       65.8% (give or take 0.7%)
Gave up                    14.3% (give or take 0.5%)
Average wait               27 s (give or take 1.0 s)
19 in 20 waited less than  2 min 32 s

Busy
  Amina   53.8%
  Baraka  46.7%
```

It also shows every hour. In the help desk scenario the worst one is 12:00, when Amina is at lunch and only 37% of calls are answered in time.

**`staff`** finds the fewest agents that reach the target in every hour. It starts from the formula, adds an agent to the first hour that misses, and then takes agents away for as long as every hour still makes it.

## A scenario

```ini
[day]
open = 08:00-17:00

[calls]
per_hour = 12 22 30 28 16 18 26 22 12    # one number for each hour, or one for all of them
patience = exponential 4m                # leave it out if callers wait for ever
pick = fastest                           # or: longest idle

[agent Amina]
handle = lognormal 2.5m 1.5m             # the average and the spread
shift = 08:00-12:00 13:00-17:00

[target]
within = 30s
share = 80%
```

A time can be `constant`, `exponential`, `uniform`, `lognormal`, a `table` of values with their chances (`table 1m:30% 2m:70%`), or a `list` to use in order. A caller who gives up counts as a miss.

## Decisions worth knowing

- **Agents of different speed.** Each call gets a difficulty when it arrives, and each agent turns that into a time. A slower agent takes longer over the same call, so two set-ups can be compared on exactly the same calls.
- **Calls that vary by hour.** The gap to the next call is drawn as an amount of "expected calls" and used up at the rate of whatever hour it falls in. A quiet hour can run into a busy one without a jump.
- **The end of a shift.** An agent finishes the call they are on. After closing no new calls come, and whoever is on the last shift answers the ones still waiting.
- **The same answer every time.** A seed belongs to a day and not to a processor, so a run gives the same figures on 1 core or 16.
- **Quiet days.** Shares are taken over all calls, not averaged from one share for each day, which would count a quiet day as much as a busy one.

## How it is checked

```bash
ctest --test-dir build --output-on-failure
```

- A short day worked out by hand, event by event.
- Erlang's formula for waits and for calls answered in time, and the Pollaczek-Khinchine formula for one agent with a fixed handling time. The simulation has to land on both.
- With exponential patience, the number who give up has to equal the average queue divided by the average patience.
- Little's law on a single day, to six decimal places: the area under the queue is the time that people waited.
- 200 random days where every call is accounted for after every event.

CI runs this with GCC, Visual C++, and Clang with the address and undefined behaviour sanitizers.

## Not covered

- Everyone can take every call. There are no skills, languages or priority callers.
- Someone who gives up does not ring back, though in real life many do.
- `staff` plans by the hour and does not turn the numbers into shifts that people could work.
