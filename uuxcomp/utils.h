#ifndef UTILS_H_
#define UTILS_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <sys/types.h>


#define CRLF "\r\n"
#define DCRLF "\r\n\r\n"
#define LF "\n"
#define CR "\r"

char *uuxcomp_determine_linebreak(const char *s);

/* memmem() work-alike, kept local so we don't depend on _GNU_SOURCE feature
 * macros being set the same way on every build host.  Returns a pointer to the
 * first occurrence of needle within the first haystack_len bytes of haystack,
 * or NULL. */
char *uuxcomp_mem_find(const char *haystack, size_t haystack_len,
                       const char *needle, size_t needle_len);

/* Locate the first blank line (line_break immediately followed by the same
 * line_break) within the first len bytes of buf.  Returns a pointer to the
 * start of the blank line (the first line_break), or NULL. */
char *uuxcomp_find_blank_line(const char *buf, size_t len, const char *line_break);

/* An envelope address uuxcomp may hand to a transport: no whitespace and no
 * control characters.  uux joins its arguments with spaces and splits them
 * again, so a space in an address (legal in a quoted local part) would turn
 * the rest of it into separate uux arguments: "sys!file" file transfers and
 * "<" / ">" redirections. */
bool uuxcomp_safe_address(const char *s);

/* Run a program without a shell.  argv[0] is looked up in PATH and every
 * argv element reaches the program as one argument, untouched: nothing in
 * an e-mail address is ever parsed by /bin/sh. */

/* popen(..., "w") work-alike: returns a stream connected to the program's
 * stdin and stores the child's pid in *pid, or returns NULL. */
FILE *uuxcomp_popen_argv(char *const argv[], pid_t *pid);

/* Close the stream and wait for the child; returns its wait status, or -1. */
int uuxcomp_pclose_argv(FILE *fp, pid_t pid);

/* Run the program with stdin read from stdin_path and wait for it; returns
 * its wait status, or -1. */
int uuxcomp_run_argv(char *const argv[], const char *stdin_path);


#endif // UTILS_H_
