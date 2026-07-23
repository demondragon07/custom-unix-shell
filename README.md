# myshell — a Unix shell written from scratch in C

A minimal but functional command-line shell, implementing the same
read → parse → execute loop that real shells like `bash` use under the hood.

## Features

- Interactive prompt showing the current working directory
- Built-in commands: `cd`, `exit`, `history`, `help`
- Runs any external program via `fork()` + `execvp()`
- I/O redirection: `>` (overwrite), `>>` (append), `<` (input)
- Single pipe support: `cmd1 | cmd2`
- Command history (last 100 commands)

## Build & Run

```bash
make
./myshell
```

## Example session

```
myshell:/home/user$ ls
Makefile  README.md  shell.c
myshell:/home/user$ echo hello > out.txt
myshell:/home/user$ cat out.txt
hello
myshell:/home/user$ ls | wc -l
3
myshell:/home/user$ cd ..
myshell:/home$ history
   1  ls
   2  echo hello > out.txt
   3  cat out.txt
   4  ls | wc -l
   5  cd ..
myshell:/home$ exit
```

## How it works (the short version)

1. **Read** — `read_line()` reads one line of input using `getline()`.
2. **Parse** — `split_line()` tokenizes the line on whitespace into an
   argument array (`argv`-style), the same shape `execvp()` expects.
3. **Execute** — `execute()` checks:
   - Is there a `|`? → split into two commands and run `launch_piped()`.
   - Is it a built-in (`cd`, `exit`, `history`, `help`)? → run it directly
     in the shell's own process (this matters — see below).
   - Otherwise → `launch_single()`: `fork()` a child process, and in the
     child, `execvp()` replaces that child's memory image with the
     requested program. The parent calls `waitpid()` to wait for it to finish.

### Why `cd` has to be a built-in

`fork()` creates a full copy of the shell process. If `cd` ran inside a
forked child, only that child's working directory would change — and the
child exits immediately after, so the change would have no effect on the
shell itself. `cd` (and `exit`) must run directly in the shell's own
process, not a forked one.

### How redirection works

Before `execvp()` is called, `strip_redirection()` scans the argument list
for `<`, `>`, `>>`, opens the target file, and uses `dup2()` to make that
file descriptor take over file descriptor 0 (stdin) or 1 (stdout) in the
**child** process only — so the redirected file only affects that one
command, not the shell itself.

### How piping works

`launch_piped()` creates a kernel pipe with `pipe(fd)`, which returns two
file descriptors: `fd[0]` (read end) and `fd[1]` (write end). It then forks
twice — once per command — and uses `dup2()` so the first command's stdout
points at the pipe's write end, and the second command's stdin points at
the pipe's read end. The kernel handles moving bytes from one to the other.

## Known limitations (good to mention in an interview — shows you understand the scope)

- Only a single pipe is supported (`a | b`, not `a | b | c`)
- No support for `&&`, `||`, or background jobs (`&`)
- No tab-completion or arrow-key history recall (readline not used)
- No quoting/escaping — arguments are split on plain whitespace

These are natural "what would you add next" answers if asked in an interview.
