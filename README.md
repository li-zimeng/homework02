# Homework 2: Pipe Flow
- Student Name: Zimeng Li, Chen Yang
- Environment: macOS 


## Overview
This project implements a small interpreter called **flow**, which reads a `.flow` configuration file and builds UNIX-style process pipelines automatically.  
The goal is to reproduce shell redirection and piping behavior using a structured description language.


## Features
- `node=` defines a process with a specific command.  
- `pipe=` connects the output of one component to the input of another.  
- `concatenate=` executes multiple components in sequence and merges their outputs.  
- `stderr=` captures a node’s standard error stream as usable output.  
- `file=` uses a file as an input source (extra credit).  
- Supports multi-level pipelines and error handling.


## Build Instructions
```bash
cd ~/flow_hw2
make
```
This produces an executable file named `flow`.

## Run Examples

### 1. filecount.flow

Equivalent to `ls | wc`

```bash
make run-filecount
```

Example output:

```
       9       9      90
```

### 2. complicated.flow

Equivalent to `(cat foo.txt ; cat foo.txt | sed 's/o/u/g') | wc`

```bash
echo "f o o" > foo.txt
make run-complicated
```

Example output:

```
f o o
f u u
       2       6      12
```

### 3. errors.flow

Equivalent to `mkdir a 2>&1 | wc`

```bash
mkdir a
make run-errors
```

Example output:

```
       1       4      22
```

### 4. fileinput.flow

Equivalent to `cat result.txt | wc`

```bash
ls > result.txt
make run-fileinput
```

Example output:

```
      26      38     429
```


## Included Files

* `flow.c`: main program implementation
* `Makefile`: build and run commands
* `filecount.flow`: example for basic pipe
* `complicated.flow`: example with concatenate
* `errors.flow`: example with stderr redirection
* `fileinput.flow`: example with file input (extra credit)



## Design Summary

* The program uses `fork()`, `pipe()`, `dup2()`, and `exec()` to manage processes and I/O streams.
* Each `.flow` component is executed as a process whose output can be connected to others.
* The parser reads and interprets the `.flow` file line by line, supporting flexible formatting and comments.
* The implementation covers all required and extra credit features.










### Homework 02 – Pipe Flow

#### Design Overview
This project implements a mini data-flow interpreter (`flow.c`) that reads a `.flow` configuration file describing nodes, pipes, concatenations, stderr redirections, and optional file sources.  
Each component is executed using `fork()`, `pipe()`, `dup2()`, and `exec()` system calls to reproduce shell-style process chaining.

#### Implementation Highlights
- **Node:** Runs a single command.
- **Pipe:** Connects the stdout of one component to the stdin of another.
- **Concatenate:** Executes multiple components sequentially and streams their outputs one after another.
- **Stderr:** Captures a node’s stderr as a data stream.
- **File (extra credit):** Uses a file as an input source.

Parsing is performed line-by-line to build an in-memory `FlowGraph` structure, and execution recursively resolves dependencies.

#### Test Files
| File | Description |
|------|--------------|
| `filecount.flow` | Equivalent to `ls | wc` |
| `complicated.flow` | Equivalent to `(cat foo.txt ; cat foo.txt \| sed 's/o/u/g') \| wc` |
| `your_tests.flow` | Custom test demonstrating concatenate + stderr |

#### Extra Credit Claim
Extra credit path: **stderr + concatenate**

Component name: `final_test` in `your_tests.flow`  
This test demonstrates the combination of a normal output stream with a captured stderr stream — showing correct handling of both sources.  
Most students may only test normal stdout chaining but ignore error-stream concatenation.

#### Compilation & Run
```bash
gcc flow.c -o flow
./flow filecount.flow doit
./flow complicated.flow shenanigan
./flow your_tests.flow final_test
