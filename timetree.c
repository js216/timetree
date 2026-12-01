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
static time_t now;       // time of the entry being entered
static time_t last_time; // time of the last entry in the log, or 0
static struct termios saved_tio;
static int raw_mode;

static int is_utf8_cont(int c)
{
   return (c & 0xC0) == 0x80;
}

/* Print spaces from column col up to TIME_COL (at least one), then the
 * timestamp t, ending the line. */
static void print_time(int col, time_t t)
{
   char ts[TIME_LEN + 1];
   strftime(ts, sizeof(ts), TIME_FMT, localtime(&t));
   int pad = TIME_COL - col;
   printf("%*s%s\n", pad > 0 ? pad : 1, "", ts);
}

/* Print a log line as it looked when it was typed: indentation, command,
 * and the timestamp in its column. */
static void print_log_line(int lvl, const char *cmd, time_t t)
{
   int col = 0;
   for (int i = 0; i < lvl; i++, col += 3)
      printf("   ");
   for (const char *p = cmd; *p && *p != '\n' && *p != '\r'; p++) {
      putchar(*p);
      if (!is_utf8_cont((unsigned char)*p))
         col++;
   }
   print_time(col, t);
}

static void open_log(const char *fname)
{
   FILE *fd = fopen(fname, "r");
   if (!fd) {
      level = 0;
      return;
   }

   // determine current level, and where the still-open group starts
   long open_start = 0;
   long pos        = ftell(fd);
   while (fgets(line, sizeof(line), fd)) {
      unsigned char *p = (unsigned char *)line;
      long t           = strtol(line, NULL, 10);
      if (t > 0)
         last_time = (time_t)t;
      while (isspace(*p) || isdigit(*p))
         p++;
      if (*p == '[') {
         if (level == 0)
            open_start = pos;
         level++;
      } else if (*p == ']') {
         if (level < 0) {
            ERROR("No task to close");
            exit(1);
         }
         level--;
      }
      pos = ftell(fd);
   }

   // print out the unclosed group in full
   if (level > 0 && fseek(fd, open_start, SEEK_SET) == 0) {
      int lvl = 0;
      while (fgets(line, sizeof(line), fd)) {
         char *p  = line;
         time_t t = (time_t)strtol(p, &p, 10);
         while (isspace((unsigned char)*p))
            p++;
         if (*p == '[') {
            print_log_line(lvl, p, t);
            lvl++;
         } else if (*p == ']') {
            print_log_line(lvl, p, t);
            lvl--;
         }
      }
      fflush(stdout);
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

/* Read a command line from the terminal, echoing it ourselves, and refuse
 * input past max_cols screen columns. Returns the number of columns typed;
 * the cursor is left at the end of the input. */
static int read_tty_line(int max_cols)
{
   int len = 0, cols = 0;

   fflush(stdout); // show the indentation before waiting for input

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
   return cols;
}

/* If the command ends in "@HH:MM", strip that off and set now to that time.
 * The date is that of the last log entry, or the next day if the time would
 * otherwise come before that entry. Returns an error message, or NULL. */
static const char *apply_time_suffix(void)
{
   static char err[80];
   char *end = line + strcspn(line, "\r\n");
   char *at  = strrchr(line, '@');
   if (!at)
      return NULL;

   // must be exactly @H:MM or @HH:MM at the end of the line
   char *p = at + 1;
   int ndig = 0;
   while (p < end && isdigit((unsigned char)*p) && ndig < 3)
      p++, ndig++;
   if (ndig < 1 || ndig > 2 || p + 3 != end || p[0] != ':' ||
       !isdigit((unsigned char)p[1]) || !isdigit((unsigned char)p[2]))
      return NULL;

   int hour = atoi(at + 1), min = atoi(p + 1);
   if (hour > 23 || min > 59) {
      snprintf(err, sizeof(err), "Invalid time %.*s", (int)(end - at - 1),
               at + 1);
      return err;
   }

   time_t base = last_time ? last_time : now;
   struct tm tm;
   time_t t = 0;
   for (int day = 0; day < 2; day++) {
      tm          = *localtime(&base);
      tm.tm_mday += day;
      tm.tm_hour  = hour;
      tm.tm_min   = min;
      tm.tm_sec   = 0;
      tm.tm_isdst = -1;
      t           = mktime(&tm);
      if (t >= base)
         break;
   }
   if (t > now) {
      char ts[TIME_LEN + 1];
      strftime(ts, sizeof(ts), TIME_FMT, localtime(&t));
      snprintf(err, sizeof(err), "%s is in the future", ts);
      return err;
   }
   now = t;

   // drop the suffix and any spaces before it from the logged command
   while (at > line && at[-1] == ' ')
      at--;
   strcpy(at, "\n");
   return NULL;
}

/* Read one command into line and set now to its time. Returns 0 if the
 * command was rejected and has to be entered again. */
static int read_cmd_line(void)
{
   // indentation, then the input, then at least one space before the time
   int max_cols = TIME_COL - 3 * level - 1;
   int col      = 3 * level;

   if (raw_mode) {
      col += read_tty_line(max_cols);
   } else if (!fgets(line, sizeof(line), stdin)) {
      exit(0);
   }

   now             = time(NULL);
   const char *err = apply_time_suffix();
   if (err) {
      if (raw_mode)
         printf("\n");
      ERROR("%s", err);
      return 0;
   }

   if (raw_mode) {
      print_time(col, now);
      fflush(stdout);
   }
   return 1;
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
      if (!read_cmd_line())
         continue;
      parse_cmd_line(argv[1]);
      write_log(argv[1]);
      last_time = now;
      if (level == 0) {
         print_summary(argv[1], 1);
         exit(0);
      }
   }
}

// end file timetree.c
