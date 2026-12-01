/**
 * timetree --- a program to keep track of nested tasks
 *
 * Copyright 2025 Jakob Kastelic
 * SPDX-License-Identifier: MIT
 */

#include "timetree.h"
#include <ctype.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

static char line[MAX_LINE];
static int level;
static time_t now;
static struct termios saved_tio;
static int raw_mode;

static void open_log(const char *fname)
{
   FILE *fd = fopen(fname, "r");
   if (!fd) {
      level = 0;
      return;
   }

   // determine current level
   while (fgets(line, sizeof(line), fd)) {
      unsigned char *p = (unsigned char *)line;
      while (isspace(*p) || isdigit(*p))
         p++;
      if (*p == '[') {
         level++;
      } else if (*p == ']') {
         if (level < 0) {
            ERROR("No task to close");
            exit(1);
         }
         level--;
      }
   }

   fclose(fd);
}

static void restore_terminal(void)
{
   if (raw_mode) {
      tcsetattr(STDIN_FILENO, TCSAFLUSH, &saved_tio);
      raw_mode = 0;
   }
}

static void on_signal(int sig)
{
   restore_terminal();
   signal(sig, SIG_DFL);
   raise(sig);
}

static void enter_raw_mode(void);

static void on_suspend(int sig)
{
   restore_terminal();
   signal(sig, SIG_DFL);
   raise(sig);
   // resumed
   signal(sig, on_suspend);
   enter_raw_mode();
}

static void enter_raw_mode(void)
{
   if (raw_mode || !isatty(STDIN_FILENO))
      return;
   if (tcgetattr(STDIN_FILENO, &saved_tio) != 0)
      return;
   struct termios tio = saved_tio;
   tio.c_lflag &= ~(ICANON | ECHO);
   tio.c_cc[VMIN]  = 1;
   tio.c_cc[VTIME] = 0;
   if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &tio) != 0)
      return;
   raw_mode = 1;
}

static int is_utf8_cont(int c)
{
   return (c & 0xC0) == 0x80;
}

/* Read a command line from the terminal, echoing it ourselves, and refuse
 * input past max_cols screen columns. On Enter, the timestamp is printed at
 * TIME_COL on the same line. */
static void read_tty_line(int max_cols)
{
   int len = 0, cols = 0;

   while (1) {
      unsigned char c;
      if (read(STDIN_FILENO, &c, 1) != 1)
         exit(0);

      if (c == '\r' || c == '\n') {
         break;
      } else if (c == 0x04) { // Ctrl-D
         if (len == 0) {
            printf("\n");
            exit(0);
         }
      } else if (c == 0x7F || c == '\b') {
         if (len == 0)
            continue;
         while (len > 0 && is_utf8_cont((unsigned char)line[len - 1]))
            len--;
         len--;
         cols--;
         printf("\b \b");
      } else if (c == 0x15) { // Ctrl-U
         for (; cols > 0; cols--)
            printf("\b \b");
         len = 0;
      } else if (c == 0x1B) { // escape sequence (arrow keys, ...): ignore
         if (read(STDIN_FILENO, &c, 1) != 1)
            exit(0);
         if (c == '[' || c == 'O') {
            do {
               if (read(STDIN_FILENO, &c, 1) != 1)
                  exit(0);
            } while (c < 0x40 || c > 0x7E);
         }
      } else if (c < 0x20) {
         // other control characters: ignore
      } else if (is_utf8_cont(c)) {
         // continuation of an accepted multibyte character
         if (len > 0 && len < MAX_LINE - 2 &&
             ((unsigned char)line[len - 1] >= 0xC0 ||
              is_utf8_cont((unsigned char)line[len - 1]))) {
            line[len++] = c;
            putchar(c);
         }
      } else if (cols < max_cols && len < MAX_LINE - 6) {
         line[len++] = c;
         cols++;
         putchar(c);
      } else {
         putchar('\a');
      }
      fflush(stdout);
   }

   line[len++] = '\n';
   line[len]   = '\0';

   now = time(NULL);
   char ts[TIME_LEN + 1];
   strftime(ts, sizeof(ts), TIME_FMT, localtime(&now));
   printf("%*s%s\n", max_cols - cols + 1, "", ts);
   fflush(stdout);
}

static void read_cmd_line(void)
{
   // indentation, then the input, then at least one space before the time
   int max_cols = TIME_COL - 3 * level - 1;

   if (raw_mode) {
      read_tty_line(max_cols);
      return;
   }

   if (!fgets(line, sizeof(line), stdin)) {
      exit(0);
   }
   now = time(NULL);
}

static void parse_cmd_line(char *fname)
{
   if (line[0] == '[') {
      if (level >= MAX_TREE_DEPTH) {
         ERROR("Too many nested tasks");
         exit(1);
      }
      level++;
   } else if (line[0] == ']') {
      if (level <= 0) {
         print_summary(fname, 0);
         exit(0);
      }
      level--;
   } else {
      ERROR("Unknown command");
      exit(1);
   }
}

static void print_indentation(void)
{
   for (int i = 0; i < level; i++)
      printf("   ");
}

static void write_log(const char *const fname)
{
   FILE *fd = fopen(fname, "a");
   if (!fd) {
      ERROR("cannot open file");
      exit(1);
   }

   fprintf(fd, "%ld ", (long)now);
   fprintf(fd, "%s", line);

   fflush(fd);
   fclose(fd);
}

int main(int argc, char **argv)
{
   if (argc != 2) {
      fprintf(stderr, "Usage: %s log.txt\n", argv[0]);
      return 1;
   }

   open_log(argv[1]);

   enter_raw_mode();
   atexit(restore_terminal);
   signal(SIGINT, on_signal);
   signal(SIGTERM, on_signal);
   signal(SIGHUP, on_signal);
   signal(SIGTSTP, on_suspend);

   while (1) {
      print_indentation();
      read_cmd_line();
      parse_cmd_line(argv[1]);
      write_log(argv[1]);
      if (level == 0) {
         print_summary(argv[1], 1);
         exit(0);
      }
   }
}

// end file timetree.c
