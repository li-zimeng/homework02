// Homework 2: Pipe Flow
// Build: gcc flow.c -o flow
// Run:   ./flow <file.flow> <final_component_name>

#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <errno.h>

//  Limits 
#define MAX_NAME        128
#define MAX_CMD         512
#define MAX_NODES       256
#define MAX_PIPES       256
#define MAX_STDERRS     256
#define MAX_CONCATS     256
#define MAX_FILES       256
#define MAX_PARTS       64
#define MAX_LINESZ      1024

//  Types 
typedef enum {
    COMP_UNKNOWN = 0,
    COMP_NODE,
    COMP_PIPE,
    COMP_CONCAT,
    COMP_STDERR,
    COMP_FILESRC  
} CompType;

// Forward declare graph for lookups
struct FlowGraph;

//  Components 
typedef struct {
    char name[MAX_NAME];
    char command[MAX_CMD];
} Node;

typedef struct {
    char name[MAX_NAME];
    char from[MAX_NAME]; // node/pipe/concat/stderr/file
    char to[MAX_NAME];   
} PipeComp;

typedef struct {
    char name[MAX_NAME];
    char from_node[MAX_NAME]; 
} StderrComp;

typedef struct {
    char name[MAX_NAME];
    int  parts;
    char part_names[MAX_PARTS][MAX_NAME]; 
} ConcatComp;

typedef struct {
    char name[MAX_NAME];
    char filename[MAX_CMD];
} FileComp;

//  Graph 
typedef struct FlowGraph {
    Node       nodes[MAX_NODES];     int node_count;
    PipeComp   pipes[MAX_PIPES];     int pipe_count;
    StderrComp stderrs[MAX_STDERRS]; int stderr_count;
    ConcatComp concats[MAX_CONCATS]; int concat_count;
    FileComp   files[MAX_FILES];     int file_count;
} FlowGraph;

//  Utils 
static char* ltrim(char *s) {
    while (*s==' '||*s=='\t'||*s=='\r'||*s=='\n') s++;
    return s;
}
static void rtrim_inplace(char *s) {
    size_t n = strlen(s);
    while (n>0 && (s[n-1]==' '||s[n-1]=='\t'||s[n-1]=='\r'||s[n-1]=='\n')) { s[n-1]=0; n--; }
}
static char* trim(char *s) { s = ltrim(s); rtrim_inplace(s); return s; }

static void die(const char *msg) {
    perror(msg);
    exit(1);
}

static void exec_command_string(const char *cmd) {
    execl("/bin/sh", "sh", "-c", cmd, (char*)NULL);
    perror("exec command failed");
    _exit(127);
}

//  Lookups 
static Node* find_node(FlowGraph *fg, const char *name) {
    for (int i=0;i<fg->node_count;i++) if (strcmp(fg->nodes[i].name,name)==0) return &fg->nodes[i];
    return NULL;
}
static PipeComp* find_pipe(FlowGraph *fg, const char *name) {
    for (int i=0;i<fg->pipe_count;i++) if (strcmp(fg->pipes[i].name,name)==0) return &fg->pipes[i];
    return NULL;
}
static StderrComp* find_stderr(FlowGraph *fg, const char *name) {
    for (int i=0;i<fg->stderr_count;i++) if (strcmp(fg->stderrs[i].name,name)==0) return &fg->stderrs[i];
    return NULL;
}
static ConcatComp* find_concat(FlowGraph *fg, const char *name) {
    for (int i=0;i<fg->concat_count;i++) if (strcmp(fg->concats[i].name,name)==0) return &fg->concats[i];
    return NULL;
}
static FileComp* find_file(FlowGraph *fg, const char *name) {
    for (int i=0;i<fg->file_count;i++) if (strcmp(fg->files[i].name,name)==0) return &fg->files[i];
    return NULL;
}

static CompType identify_type(FlowGraph *fg, const char *name) {
    if (find_node(fg,name))   return COMP_NODE;
    if (find_pipe(fg,name))   return COMP_PIPE;
    if (find_concat(fg,name)) return COMP_CONCAT;
    if (find_stderr(fg,name)) return COMP_STDERR;
    if (find_file(fg,name))   return COMP_FILESRC;
    return COMP_UNKNOWN;
}

//  Execution Core 

static void stream_copy(int in_fd, int out_fd) {
    char buf[8192];
    ssize_t r;
    while ((r = read(in_fd, buf, sizeof(buf))) > 0) {
        ssize_t off = 0;
        while (off < r) {
            ssize_t w = write(out_fd, buf + off, r - off);
            if (w < 0) {
                _exit(0);
            }
            off += w;
        }
    }
}

// Forward declaration
static int component_to_read_fd(FlowGraph *fg, const char *comp_name);

// Run a NODE and send its STDOUT to out_fd 
static void run_node_to_fd(Node *node, int out_fd, int maybe_in_fd /* -1 if none */) {
    if (maybe_in_fd >= 0) {
        if (dup2(maybe_in_fd, STDIN_FILENO) < 0) die("dup2 node stdin");
    }
    if (dup2(out_fd, STDOUT_FILENO) < 0) die("dup2 node stdout");
    // Close extra fds
    exec_command_string(node->command);
}

// Run STDERR component
static void run_stderr_to_fd(FlowGraph *fg, StderrComp *sc, int out_fd) {
    Node *node = find_node(fg, sc->from_node);
    if (!node) {
        fprintf(stderr, "stderr '%s' refers to unknown node '%s'\n", sc->name, sc->from_node);
        _exit(2);
    }
    int devnull = open("/dev/null", O_WRONLY);
    if (devnull < 0) die("open /dev/null");
    if (dup2(devnull, STDOUT_FILENO) < 0) die("dup2 /dev/null to stdout");
    close(devnull);
    if (dup2(out_fd, STDERR_FILENO) < 0) die("dup2 stderr");
    exec_command_string(node->command);
}

// Run FILE source
static void run_file_to_fd(FileComp *fc, int out_fd) {
    int fd = open(fc->filename, O_RDONLY);
    if (fd < 0) {
        perror("open file failed");
        _exit(3);
    }
    stream_copy(fd, out_fd);
    close(fd);
    _exit(0);
}

// Run CONCAT
static void run_concat_to_fd(FlowGraph *fg, ConcatComp *cc, int out_fd) {
    for (int i=0;i<cc->parts;i++) {
        const char *pname = cc->part_names[i];
        int rfd = component_to_read_fd(fg, pname);
        if (rfd < 0) {
            fprintf(stderr, "concat '%s': part '%s' not found or failed\n", cc->name, pname);
            _exit(4);
        }
        stream_copy(rfd, out_fd);
        close(rfd);
        while (waitpid(-1, NULL, WNOHANG) > 0) {}
    }
    _exit(0);
}

// Run PIPE
static void run_pipe_to_fd(FlowGraph *fg, PipeComp *pc, int out_fd) {
    Node *to = find_node(fg, pc->to);
    if (!to) {
        fprintf(stderr, "pipe '%s': destination node '%s' not found\n", pc->name, pc->to);
        _exit(5);
    }
    int src_rfd = component_to_read_fd(fg, pc->from);
    if (src_rfd < 0) {
        fprintf(stderr, "pipe '%s': source '%s' not found\n", pc->name, pc->from);
        _exit(6);
    }

    run_node_to_fd(to, out_fd, src_rfd);
    _exit(127);
}

// Return a read-end FD
static int component_to_read_fd(FlowGraph *fg, const char *comp_name) {
    int p[2];
    if (pipe(p) < 0) die("pipe");

    pid_t pid = fork();
    if (pid < 0) die("fork");

    if (pid == 0) {
        close(p[0]);

        CompType t = identify_type(fg, comp_name);
        switch (t) {
            case COMP_NODE: {
                Node *n = find_node(fg, comp_name);
                run_node_to_fd(n, p[1], -1);
                break;
            }
            case COMP_PIPE: {
                PipeComp *pc = find_pipe(fg, comp_name);
                run_pipe_to_fd(fg, pc, p[1]);
                break;
            }
            case COMP_CONCAT: {
                ConcatComp *cc = find_concat(fg, comp_name);
                run_concat_to_fd(fg, cc, p[1]);
                break;
            }
            case COMP_STDERR: {
                StderrComp *sc = find_stderr(fg, comp_name);
                run_stderr_to_fd(fg, sc, p[1]);
                break;
            }
            case COMP_FILESRC: {
                FileComp *fc = find_file(fg, comp_name);
                run_file_to_fd(fc, p[1]);
                break;
            }
            default:
                fprintf(stderr, "Unknown component '%s'\n", comp_name);
                _exit(42);
        }
        close(p[1]);
        _exit(0);
    }

    close(p[1]);
    return p[0];
}

// Execute top-level
static void execute_final(FlowGraph *fg, const char *final_name) {
    int rfd = component_to_read_fd(fg, final_name);
    if (rfd < 0) {
        fprintf(stderr, "Final component '%s' not found\n", final_name);
        exit(1);
    }

    stream_copy(rfd, STDOUT_FILENO);
    close(rfd);

    while (wait(NULL) > 0) {}
}

//  Parser 
static void parse_flow_file(FlowGraph *fg, const char *filename) {
    FILE *fp = fopen(filename, "r");
    if (!fp) die("open .flow");

    char line[MAX_LINESZ];
    Node *cur_node = NULL;
    PipeComp *cur_pipe = NULL;
    ConcatComp *cur_concat = NULL;

    while (fgets(line, sizeof(line), fp)) {
        char *s = trim(line);
        if (*s=='\0' || *s=='#') continue;

        if (strncmp(s, "node=", 5) == 0) {
            cur_node = &fg->nodes[fg->node_count++];
            memset(cur_node, 0, sizeof(*cur_node));
            strncpy(cur_node->name, trim(s+5), MAX_NAME-1);
            cur_pipe = NULL; cur_concat = NULL;
        }
        else if (strncmp(s, "command=", 8) == 0) {
            if (!cur_node) {
                fprintf(stderr, "Error: 'command=' appears before a 'node='\n");
                exit(2);
            }
            strncpy(cur_node->command, trim(s+8), MAX_CMD-1);
        }
        else if (strncmp(s, "pipe=", 5) == 0) {
            cur_pipe = &fg->pipes[fg->pipe_count++];
            memset(cur_pipe, 0, sizeof(*cur_pipe));
            strncpy(cur_pipe->name, trim(s+5), MAX_NAME-1);
            cur_node = NULL; cur_concat = NULL;
        }
        else if (strncmp(s, "from=", 5) == 0) {
            if (cur_pipe) {
                strncpy(cur_pipe->from, trim(s+5), MAX_NAME-1);
            } else {
            }
        }
        else if (strncmp(s, "to=", 3) == 0) {
            if (cur_pipe) {
                strncpy(cur_pipe->to, trim(s+3), MAX_NAME-1);
            } else {
                fprintf(stderr, "Error: 'to=' found without active pipe\n");
                exit(2);
            }
        }
        else if (strncmp(s, "stderr=", 7) == 0) {
            StderrComp *sc = &fg->stderrs[fg->stderr_count++];
            memset(sc, 0, sizeof(*sc));
            strncpy(sc->name, trim(s+7), MAX_NAME-1);
            static StderrComp *pending_stderr = NULL;
            pending_stderr = sc;

            long pos = ftell(fp);
            while (fgets(line, sizeof(line), fp)) {
                char *t = trim(line);
                if (*t=='\0' || *t=='#') { pos = ftell(fp); continue; }
                if (strncmp(t, "from=", 5) == 0) {
                    strncpy(sc->from_node, trim(t+5), MAX_NAME-1);
                    pos = ftell(fp);
                    break;
                } else {
                    fseek(fp, pos, SEEK_SET);
                    break;
                }
            }
        }
        else if (strncmp(s, "concatenate=", 12) == 0) {
            cur_concat = &fg->concats[fg->concat_count++];
            memset(cur_concat, 0, sizeof(*cur_concat));
            strncpy(cur_concat->name, trim(s+12), MAX_NAME-1);
            cur_concat->parts = 0;
            cur_node = NULL; cur_pipe = NULL;
        }
        else if (strncmp(s, "parts=", 6) == 0) {
            if (!cur_concat) { fprintf(stderr, "Error: 'parts=' outside concatenate\n"); exit(2); }
            cur_concat->parts = atoi(trim(s+6));
            if (cur_concat->parts < 0 || cur_concat->parts > MAX_PARTS) {
                fprintf(stderr, "Error: invalid parts count for concatenate '%s'\n", cur_concat->name);
                exit(2);
            }
        }
        else if (strncmp(s, "part_", 5) == 0) {
            if (!cur_concat) { fprintf(stderr, "Error: 'part_n=' outside concatenate\n"); exit(2); }
            char *eq = strchr(s, '=');
            if (!eq) { fprintf(stderr, "Error: malformed part_n line\n"); exit(2); }
            char *val = trim(eq+1);
            int idx = -1;
            char numbuf[16]={0};
            for (int i=5; s[i] && s[i] != '=' && i< (int)sizeof(numbuf)+5; i++) {
                if (s[i] >= '0' && s[i] <= '9') {
                    char t[2] = { s[i], 0 };
                    strncat(numbuf, t, sizeof(numbuf)-1);
                }
            }
            if (numbuf[0]) idx = atoi(numbuf);
            if (idx < 0 || idx >= MAX_PARTS) { fprintf(stderr, "Error: invalid part index\n"); exit(2); }
            strncpy(cur_concat->part_names[idx], val, MAX_NAME-1);
        }
        else if (strncmp(s, "file=", 5) == 0) {
            FileComp *fc = &fg->files[fg->file_count++];
            memset(fc, 0, sizeof(*fc));
            strncpy(fc->name, trim(s+5), MAX_NAME-1);
            long pos = ftell(fp);
            if (fgets(line, sizeof(line), fp)) {
                char *t = trim(line);
                if (strncmp(t, "name=", 5) == 0) {
                    strncpy(fc->filename, trim(t+5), MAX_CMD-1);
                } else {
                    fprintf(stderr, "Error: expected 'name=' after 'file='\n");
                    exit(2);
                }
            } else {
                fprintf(stderr, "Error: unexpected EOF after 'file='\n");
                exit(2);
            }
            cur_node=NULL; cur_pipe=NULL; cur_concat=NULL;
        }
        else {
        }
    }

    fclose(fp);
}

//  Main 
int main(int argc, char *argv[]) {
    if (argc != 3) {
        fprintf(stderr, "Usage: %s <file.flow> <final_component_name>\n", argv[0]);
        return 1;
    }

    FlowGraph fg; memset(&fg, 0, sizeof(fg));
    parse_flow_file(&fg, argv[1]);

    execute_final(&fg, argv[2]);
    return 0;
}
