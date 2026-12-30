# RBASIC

A structured BASIC interpreter for Linux, written in C.

RBASIC reads a BASIC source file and runs it. It is one C file with no dependencies beyond the standard library, and it runs in your terminal, so you can use any editor you like. Programs are written in a structured style: named `SUB` and `FUNCTION` procedures, block `IF`, `SELECT CASE` and `DO`/`LOOP`, with no line numbers required. `GOTO`, `GOSUB` and line numbers still work if you want them.

## Features

- Types: INTEGER, LONG, SINGLE, DOUBLE and STRING, with `DIM ... AS` and `CONST`
- Control flow: block and one-line `IF`, `SELECT CASE`, `FOR`, `WHILE`, `DO`/`LOOP`, `EXIT`
- Procedures: `SUB` and `FUNCTION`, with recursion, by-reference arguments and array arguments
- Arrays: multi-dimensional, with `OPTION BASE`, `REDIM`, `LBOUND` and `UBOUND`
- Output: `PRINT`, `PRINT USING`, `TAB`, `SPC`, plus `CLS`, `LOCATE` and `COLOR` through ANSI codes
- Input: `INPUT`, `LINE INPUT` and non-blocking `INKEY$`
- Text files: `OPEN`, `CLOSE`, `PRINT #`, `WRITE #`, `INPUT #`, `LINE INPUT #`, `EOF`
- Data: `DATA`, `READ` and `RESTORE`
- Running other programs with `SHELL`
- A full set of string and math functions

## Building

You need a C compiler and the math library:

```
cc -O2 -o rbasic rbasic.c -lm
```

To install it system-wide:

```
sudo cp rbasic /usr/local/bin
```

## Running a program

```
rbasic program.bas
```

Anything after the program name is passed to the program and can be read with `COMMAND$`.

You can also make a program directly executable by starting the file with a shebang line:

```
#!/usr/bin/env rbasic
PRINT "Hello from RBASIC"
```

```
chmod +x hello.bas
./hello.bas
```

The file needs Unix line endings. If you see an error like `env: 'rbasic\r': No such file or directory`, strip the carriage returns with `sed -i 's/\r$//' hello.bas`.

## A small example

```
DECLARE FUNCTION Fact& (n%)

FOR i% = 1 TO 5
  PRINT i%; "! ="; Fact&(i%)
NEXT i%
END

FUNCTION Fact& (n%)
  IF n% <= 1 THEN Fact& = 1 ELSE Fact& = n% * Fact&(n% - 1)
END FUNCTION
```

Output:

```
 1 ! = 1
 2 ! = 2
 3 ! = 6
 4 ! = 24
 5 ! = 120
```

## Demo programs

- `colatz`: follows a number through the Collatz sequence and reports the steps and the peak value
- `factr`: finds the smallest factor of a number, or tells you it is prime
- `fibo`: Fibonacci numbers and their running total
- `fizbuz`: the classic FizzBuzz game as a numbered grid
- `grid`: drops random hits onto a coloured 20 by 20 grid and builds a histogram as it runs
- `logistics`: plots the logistic map, so you can watch order turn into chaos as the rate rises
- `now`: prints the current date and time
- `testshell`: runs an external command with `SHELL`

## Not included

RBASIC has no graphics or sound. It does not support `TYPE` records, random-access or binary files, or `ON ERROR` handling. The reference manual lists everything that is and is not supported.

## Documentation

The reference manual covers the whole language, with examples: [RBASIC_Manual.pdf](RBASIC_Manual.pdf).

## License

See the [LICENSE](LICENSE) file.
