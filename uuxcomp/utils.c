#include "utils.h"

#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/wait.h>


char *uuxcomp_determine_linebreak(const char *s) {

    if (strstr(s,CRLF)!=NULL)
        return(CRLF);
    else if(strstr(s,LF)!=NULL)
        return(LF);
    else if(strstr(s,CR)!=NULL)
        return(CR);
    else
        return(NULL);
}

char *uuxcomp_mem_find(const char *haystack, size_t haystack_len,
                       const char *needle, size_t needle_len) {

    if (needle_len == 0)
        return (char *)haystack;
    if (haystack_len < needle_len)
        return NULL;

    for (size_t i = 0; i <= haystack_len - needle_len; i++) {
        if (haystack[i] == needle[0] &&
            memcmp(haystack + i, needle, needle_len) == 0)
            return (char *)(haystack + i);
    }
    return NULL;
}

char *uuxcomp_find_blank_line(const char *buf, size_t len, const char *line_break) {

    size_t lb_len = strlen(line_break);

    if (lb_len == 0 || len < 2 * lb_len)
        return NULL;

    for (size_t i = 0; i + (2 * lb_len) <= len; i++) {
        if (memcmp(buf + i, line_break, lb_len) == 0 &&
            memcmp(buf + i + lb_len, line_break, lb_len) == 0)
            return (char *)(buf + i);
    }
    return NULL;
}

bool uuxcomp_safe_address(const char *s)
{
    for (const unsigned char *c = (const unsigned char *) s; *c; c++)
    {
        if (*c <= ' ' || *c == 0x7f)   // whitespace, controls and DEL
            return false;
    }
    return true;
}

static int wait_child(pid_t pid)
{
    int status;

    while (waitpid(pid, &status, 0) == -1)
    {
        if (errno != EINTR)
            return -1;
    }
    return status;
}

FILE *uuxcomp_popen_argv(char *const argv[], pid_t *pid)
{
    int fds[2];

    if (pipe(fds) != 0)
        return NULL;

    *pid = fork();
    if (*pid == -1)
    {
        close(fds[0]);
        close(fds[1]);
        return NULL;
    }

    if (*pid == 0)
    {
        close(fds[1]);
        if (fds[0] != STDIN_FILENO)
        {
            dup2(fds[0], STDIN_FILENO);
            close(fds[0]);
        }
        execvp(argv[0], argv);
        _exit(127);
    }

    close(fds[0]);
    FILE *fp = fdopen(fds[1], "w");
    if (fp == NULL)
    {
        close(fds[1]);
        wait_child(*pid);
    }
    return fp;
}

int uuxcomp_pclose_argv(FILE *fp, pid_t pid)
{
    fclose(fp);
    return wait_child(pid);
}

int uuxcomp_run_argv(char *const argv[], const char *stdin_path)
{
    int in_fd = open(stdin_path, O_RDONLY);
    if (in_fd == -1)
        return -1;

    pid_t pid = fork();
    if (pid == -1)
    {
        close(in_fd);
        return -1;
    }

    if (pid == 0)
    {
        if (in_fd != STDIN_FILENO)
        {
            dup2(in_fd, STDIN_FILENO);
            close(in_fd);
        }
        execvp(argv[0], argv);
        _exit(127);
    }

    close(in_fd);
    return wait_child(pid);
}
