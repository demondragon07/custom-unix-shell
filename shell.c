/*
 * myshell.c — a small Unix shell written from scratch in C.
 *
 * Implements:
 *   - read -> parse -> execute loop
 *   - built-in commands: cd, exit, history, help
 *   - external command execution via fork() + execvp()
 *   - I/O redirection: >  (output), <  (input), >> (append)
 *   - a single pipe:   cmd1 | cmd2
 *
 * Build:  make
 * Run:    ./myshell
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <fcntl.h>

#define TOK_BUFSIZE 64
#define TOK_DELIM " \t\r\n\a"
#define HISTORY_SIZE 100

/* ---------- history ---------- */
char *history[HISTORY_SIZE];
int history_count = 0;

void add_history(const char *line) {
    if (history_count < HISTORY_SIZE) {
        history[history_count++] = strdup(line);
    } else {
        /* shift everything left, drop oldest */
        free(history[0]);
        for (int i = 1; i < HISTORY_SIZE; i++) history[i - 1] = history[i];
        history[HISTORY_SIZE - 1] = strdup(line);
    }
}

/* ---------- built-in command declarations ---------- */
int sh_cd(char **args);
int sh_exit(char **args);
int sh_history(char **args);
int sh_help(char **args);

char *builtin_names[] = {"cd", "exit", "history", "help"};
int (*builtin_funcs[])(char **) = {&sh_cd, &sh_exit, &sh_history, &sh_help};
int num_builtins(void) { return sizeof(builtin_names) / sizeof(char *); }

/* ---------- built-in implementations ---------- */
int sh_cd(char **args) {
    if (args[1] == NULL) {
        fprintf(stderr, "myshell: expected argument to \"cd\"\n");
    } else if (chdir(args[1]) != 0) {
        perror("myshell");
    }
    return 1; /* 1 = keep shell running */
}

int sh_exit(char **args) {
    (void)args;
    return 0; /* 0 = signal main loop to stop */
}

int sh_history(char **args) {
    (void)args;
    for (int i = 0; i < history_count; i++) {
        printf("%4d  %s\n", i + 1, history[i]);
    }
    return 1;
}

int sh_help(char **args) {
    (void)args;
    printf("myshell — a tiny Unix shell built in C\n");
    printf("Built-in commands:\n");
    for (int i = 0; i < num_builtins(); i++) {
        printf("  %s\n", builtin_names[i]);
    }
    printf("Any other command is run via fork()+execvp().\n");
    printf("Supports: >  (redirect output), >> (append), <  (redirect input), | (single pipe)\n");
    return 1;
}

/* ---------- reading input ---------- */
char *read_line(void) {
    char *line = NULL;
    size_t bufsize = 0; /* getline allocates for us */
    if (getline(&line, &bufsize, stdin) == -1) {
        if (feof(stdin)) {
            /* Ctrl-D pressed: exit cleanly like a real shell does */
            free(line);
            printf("\n");
            exit(EXIT_SUCCESS);
        } else {
            perror("myshell: getline");
            exit(EXIT_FAILURE);
        }
    }
    return line;
}

/* ---------- tokenizing ---------- */
char **split_line(char *line) {
    int bufsize = TOK_BUFSIZE, position = 0;
    char **tokens = malloc(bufsize * sizeof(char *));
    char *token;

    if (!tokens) {
        fprintf(stderr, "myshell: allocation error\n");
        exit(EXIT_FAILURE);
    }

    token = strtok(line, TOK_DELIM);
    while (token != NULL) {
        tokens[position++] = token;

        if (position >= bufsize) {
            bufsize += TOK_BUFSIZE;
            tokens = realloc(tokens, bufsize * sizeof(char *));
            if (!tokens) {
                fprintf(stderr, "myshell: allocation error\n");
                exit(EXIT_FAILURE);
            }
        }
        token = strtok(NULL, TOK_DELIM);
    }
    tokens[position] = NULL;
    return tokens;
}

/* ---------- redirection handling ----------
 * Scans args for  <, >, >>  and strips them out, opening the
 * appropriate file descriptors. Returns a cleaned argv (NULL-terminated)
 * with redirection tokens removed. Caller must free the returned array
 * (but not the individual strings, they point into the original tokens).
 */
char **strip_redirection(char **args, int *in_fd, int *out_fd) {
    int bufsize = TOK_BUFSIZE, position = 0;
    char **clean = malloc(bufsize * sizeof(char *));
    *in_fd = -1;
    *out_fd = -1;

    for (int i = 0; args[i] != NULL; i++) {
        if (strcmp(args[i], ">") == 0 && args[i + 1] != NULL) {
            *out_fd = open(args[i + 1], O_WRONLY | O_CREAT | O_TRUNC, 0644);
            i++; /* skip filename */
        } else if (strcmp(args[i], ">>") == 0 && args[i + 1] != NULL) {
            *out_fd = open(args[i + 1], O_WRONLY | O_CREAT | O_APPEND, 0644);
            i++;
        } else if (strcmp(args[i], "<") == 0 && args[i + 1] != NULL) {
            *in_fd = open(args[i + 1], O_RDONLY);
            i++;
        } else {
            clean[position++] = args[i];
            if (position >= bufsize) {
                bufsize += TOK_BUFSIZE;
                clean = realloc(clean, bufsize * sizeof(char *));
            }
        }
    }
    clean[position] = NULL;
    return clean;
}

/* ---------- launching external programs ---------- */
int launch_single(char **args) {
    int in_fd, out_fd;
    char **clean_args = strip_redirection(args, &in_fd, &out_fd);

    pid_t pid = fork();
    if (pid == 0) {
        /* child process */
        if (in_fd != -1) {
            dup2(in_fd, STDIN_FILENO);
            close(in_fd);
        }
        if (out_fd != -1) {
            dup2(out_fd, STDOUT_FILENO);
            close(out_fd);
        }
        if (execvp(clean_args[0], clean_args) == -1) {
            perror("myshell");
        }
        exit(EXIT_FAILURE);
    } else if (pid < 0) {
        perror("myshell: fork failed");
    } else {
        /* parent process: wait for child to finish */
        int status;
        waitpid(pid, &status, 0);
    }

    free(clean_args);
    return 1;
}

/* Runs "cmd1 | cmd2" — a single pipe between exactly two commands. */
int launch_piped(char **args1, char **args2) {
    int fd[2];
    if (pipe(fd) == -1) {
        perror("myshell: pipe failed");
        return 1;
    }

    pid_t p1 = fork();
    if (p1 == 0) {
        /* first command: stdout -> pipe write end */
        dup2(fd[1], STDOUT_FILENO);
        close(fd[0]);
        close(fd[1]);
        execvp(args1[0], args1);
        perror("myshell");
        exit(EXIT_FAILURE);
    }

    pid_t p2 = fork();
    if (p2 == 0) {
        /* second command: stdin <- pipe read end */
        dup2(fd[0], STDIN_FILENO);
        close(fd[0]);
        close(fd[1]);
        execvp(args2[0], args2);
        perror("myshell");
        exit(EXIT_FAILURE);
    }

    close(fd[0]);
    close(fd[1]);
    waitpid(p1, NULL, 0);
    waitpid(p2, NULL, 0);
    return 1;
}

/* ---------- executing a parsed command ---------- */
int execute(char **args) {
    if (args[0] == NULL) {
        return 1; /* empty command, nothing to do */
    }

    /* check for a pipe: "cmd1 | cmd2" */
    for (int i = 0; args[i] != NULL; i++) {
        if (strcmp(args[i], "|") == 0) {
            args[i] = NULL; /* split args into two argv lists */
            char **args1 = args;
            char **args2 = &args[i + 1];
            return launch_piped(args1, args2);
        }
    }

    /* check built-ins */
    for (int i = 0; i < num_builtins(); i++) {
        if (strcmp(args[0], builtin_names[i]) == 0) {
            return (*builtin_funcs[i])(args);
        }
    }

    /* otherwise, external command */
    return launch_single(args);
}

/* ---------- main loop ---------- */
void main_loop(void) {
    char *line;
    char **args;
    int status = 1;

    do {
        char cwd[1024];
        if (getcwd(cwd, sizeof(cwd)) != NULL) {
            printf("myshell:%s$ ", cwd);
        } else {
            printf("myshell$ ");
        }

        line = read_line();

        /* record in history before it gets destroyed by strtok */
        char *line_copy = strdup(line);
        char *trimmed = line_copy;
        while (*trimmed == ' ' || *trimmed == '\t') trimmed++;
        if (strlen(trimmed) > 1) { /* skip empty lines (just "\n") */
            trimmed[strcspn(trimmed, "\n")] = 0;
            add_history(trimmed);
        }
        free(line_copy);

        args = split_line(line);
        status = execute(args);

        free(line);
        free(args);
    } while (status);
}

int main(void) {
    main_loop();
    for (int i = 0; i < history_count; i++) free(history[i]);
    return EXIT_SUCCESS;
}
