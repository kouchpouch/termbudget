/*
 * This program is free software: you can redistribute it and/or modify 
 * it under the terms of the GNU General Public License as published by 
 * the Free Software Foundation, either version 3 of the License, 
 * or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, 
 * but WITHOUT ANY WARRANTY; without even the implied warranty of 
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU 
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along 
 * with this program. If not, see <https://www.gnu.org/licenses/>. 
 *
 * Copyright (c) 2026 termbudget
 * Author: kouchpouch <https://github.com/kouchpouch/termbudget>
 */

#include <assert.h>
#include <limits.h>
#include <limits.h>
#include <ncurses.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "benchmark.h"
#include "categories.h"
#include "cli.h"
#include "convert_csv.h"
#include "create.h"
#include "file_integrity.h"
#include "file_management.h"
#include "flags.h"
#include "helper.h"
#include "main.h"
#include "parser.h"
#include "read_init.h"
#include "tui.h"

volatile int resize_ncurses = 0;

void do_resize(void);

const char *abbr_months[] = {
	"JAN", 
	"FEB", 
	"MAR", 
	"APR",
	"MAY",
	"JUN",
	"JUL",
	"AUG",
	"SEP",
	"OCT",
	"NOV",
	"DEC"
};

const char *fullname_months[] = {
	"January", 
	"February", 
	"March", 
	"April",
	"May",
	"June",
	"July",
	"August",
	"September", /* Longest month name */
	"October",
	"November",
	"December"
};

/* GLOBAL FLAGS. Defined in flags.h, initialized here in main.c */
int debug_flag;
int cli_flag;
int verify_flag;
/* GLOBAL BENCHMARK VARS. Defined in benchmark.h, initialized here in main.c */
long double benchmark_begin, benchmark_end;
struct timespec benchmark_tp;

void mem_alloc_fail(void) 
{
	perror("Failed to allocate memory");
	exit(1);
}

void calculate_balance(struct vec2f_fin *pb, struct vec_d *pbo)
{
	FILE *fptr = open_record_csv("r");
	pb->income = 0.0;
	pb->expense = 0.0;
	int type;
	char linebuff[LINE_BUFFER] = { 0 };
	char *line;
	char *tmp;

	for (size_t i = 0; i < pbo->size; i++) {
		fseek(fptr, pbo->data[i], SEEK_SET);
		line = fgets(linebuff, sizeof(linebuff), fptr);
		if (line == NULL) {
			break;
		}
		seek_n_fields(&line, 5);
		type = x_strtok_to_int(&line, ',');
		tmp = x_strtok(&line, ',');
		if (type == 0) {
			if (tmp != NULL) {
				pb->expense += atof(tmp);
			}
		} else {
			if (tmp != NULL) {
				pb->income += atof(tmp);
			}
		}
	}
	fclose(fptr);
}

static int n_spaces(int max_x, char *str1, char *str2)
{
	return (int)(max_x - (BOX_OFFSET * 2) - strlen(str1) - strlen(str2));
}

int show_help_subwindow(void)
{
	int rows = 15;
	WINDOW *wptr = create_input_subwindow_n_rows(rows);
	int y = 1;
	int mx = getmaxx(wptr);
	int my = getmaxy(wptr);

	char line[mx];
	for (size_t i = 0; i < sizeof(line); i++) {
		line[i] = ' ';
	}
	line[sizeof(line) - 1] = '\0';

	char *key[] = {
		"a, A, F1",
		"e, E, F2",
		"r, R, F3",
		"q, Q, F4",
		"s, S, F5",
		"o, O, F6",
		"k, ARROW UP",
		"j, ARROW DN",
		"PAGE UP",
		"PAGE DN",
		"HOME",
		"END",
		"ENTER",
		"K, ^HOME",
		"?, h, H"
	};

	char *help[] = {
		"Add a category, record, or new budget",
		"Edit a record or category",
		"Select a new date to read data from",
		"Go back/quit",
		"Change sorted by method",
		"Show the yearly overview graphs",
		"Scroll up",
		"Scroll down",
		"Scroll up many",
		"Scroll down many",
		"Scroll to beginning",
		"Scroll to end",
		"Select date/view record details",
		"Move a category to the beginning",
		"Show this menu"
	};

	assert(sizeof(key) == sizeof(help));

	for (size_t i = 0; i < sizeof(key) / sizeof(char *); i++) {
		mvwprintw(wptr, y++, BOX_OFFSET, "%s%.*s%s\n", help[i], 
			      n_spaces(mx, help[i], key[i]), line, key[i]);
	}

	box(wptr, 0, 0);
	mvwxcprintw(wptr, 0, "Help");
	wrefresh(wptr);
	nc_exit_window_key(wptr);
	return my;
}

static void conditionally_free_linked_list(struct read_state *r)
{
	if (KEEP_BIT_IS_SET(r->flag)) {
		UNSET_KEEP_BIT(r->flag);
	} else {
		if (r->head != NULL) {
			if (debug_flag) {
				move(0, 0);
				printw("FREEING NODES");
				getch();
			}
			free_catg_nodes(r->head);
			r->head = NULL;
		}
	}
}

static int ncurses_main_menu(WINDOW *wptr)
{
	struct read_state rret = {
		.head = NULL
	};
	struct full_date *date;
	enum add_selection add_sel;
	int c = 0;
	bool skip_input = false;

	while (c != KEY_F(QUIT) && c != 'q') {
		nc_print_welcome(wptr);
		nc_print_main_menu_footer(wptr);
		if (debug_flag) {
			nc_print_debug_flag(wptr);
		}
		wrefresh(wptr);

		if (!skip_input) {
			c = getch();
		}

		skip_input = false;

		do_resize();
		conditionally_free_linked_list(&rret);

		switch (c) {
		case ('A'):
		case ('a'):
		case KEY_F(ADD):
			wclear(wptr);
			do_resize();
			add_sel = get_add_selection();

			switch (add_sel) {

				/* If a budget doesn't exist for the date which the user
				 * attemps to create a transaction at, create a budget. */
				case CREATE_TRANSACTION:
					create_transaction_default();
					break;

				/* This probably shouldn't even be an option
				 * ...and it's not anymore. */
				/*
				case ADD_CATG:
					ret = create_budget_record(0, 0);
					free(ret);
					break;
				*/

				case ADD_BUDGET:
					date = create_new_budget();
					if (date != NULL) {
						rret.month = date->month;
						rret.year = date->year;
						rret.flag = RRET_BYDATE;
						free(date);
						date = NULL;
						c = 'r';
						skip_input = true;
					}
					break;
				default:
					break;
			}
			break;

		case ('E'):
		case ('e'):
		case KEY_F(EDIT):
			wclear(wptr);
			break;

		case ('R'):
		case ('r'):
		case KEY_F(READ):
			wclear(wptr);
			do_resize();

			if (rret.flag == RRET_BYDATE) {
				if (rret.year == 0) { 
					nc_read_setup_default(&rret);
				} else if (rret.year > 0 && rret.month == 0) {
					nc_read_setup_year(rret.year, &rret);
				} else {
					nc_read_setup(&rret);
				}
			} else {
				nc_read_setup_default(&rret);
			}

			while (rret.flag != RRET_QUIT) {
				do_resize();
				conditionally_free_linked_list(&rret);
				if (debug_flag) {
					printw("MO: %d, YR: %d\n", rret.month, rret.year);
					refresh();
					getch();
				}
				switch (rret.flag) {
				case RRET_DEFAULT:
					nc_read_setup_default(&rret);
					break;
				case RRET_BYDATE:
					nc_read_setup(&rret);
					break;
				default:
					nc_read_setup_default(&rret);
					break;
				}
			}
			break;

		case ('Q'):
		case ('q'):
		case KEY_F(QUIT):
			wclear(wptr);
			return 1;

		case KEY_RESIZE:
			wclear(wptr);
			do_resize();
			break;

		case ('H'):
		case ('h'):
		case ('?'):
			show_help_subwindow();
			break;
		}
	}
	endwin();
	return 0;
}

static void print_usage(void)
{
	printf("\x1b[1mUsage: termbudget [OPTIONS]\x1b[0m\n\n");
	printf("OPTIONS:\n");
//	printf("-c               CLI MODE\n");
	printf("-d               DEBUG\n");
	printf("-v               NO VERIFY, does not verify csv records formatting.\n");
	printf("--convert FILE   Converts FILE to termbudget compatible CSV\n");
}

void catch_sigwinch(int sig)
{
	(void)sig;
	resize_ncurses = 1;
	ungetch(KEY_RESIZE);
}

void do_resize(void)
{
	if (resize_ncurses) {
		struct winsize ws;
		ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws); /* Get terminal size */
		resize_term((int)ws.ws_row, (int)ws.ws_col);
		refresh();
		resize_ncurses = 0;
	}
}

/* Returns true if the $USER environment variable is not set or returns "root".
 * Returns false if $USER returns a non-null string that is not 
 * "root", case is ignored. */
static bool is_root(void)
{
	char *username = getenv("USER");
	if (strcasecmp("root", username) == 0) {
		return true;
	} else if (username == NULL) {
		return true;
	} else {
		return false;
	}
}

int main(int argc, char **argv)
{
	debug_flag = 0;
	cli_flag = 0;
	verify_flag = 1;

	char opt[LINE_BUFFER] = { 0 };
	int corrected = 0;
	int flag;
	size_t i;
	size_t count;

	if (is_root()) {
		printf("%s\n", "Do not run this program as root");
		exit(1);
	}

	if (argc > 1) {
		strncpy(opt, argv[1], LINE_BUFFER - 1);
		for (i = 1; i < strlen(opt); i++) { /* Args start at 1 */
			if (opt[0] == '-') {
				switch (opt[i]) {

				case ('d'):
					debug_flag = 1;
					break;

/* CLI mode is going to be removed in the release 
 * It's a useless leftover feature. */
/*				case ('c'):
 *					cli_flag = 1;
 *					break;
 */

				case ('v'):
					verify_flag = 0;
					break;

				case ('-'):
					if (strncmp(argv[1], "--convert", LINE_BUFFER) == 0) {
						count = convert_chase_csv(argv[i + 1]);
						printf("Converted %ld records", count);
						getc(stdin);
						exit(0);
					}
					break;

				default:
					print_usage();
					exit(0);
					break;
				}
			}
		}
	}

#ifdef TB_RELATIVE_DIRS
	puts("USING RELATIVE DIRECTORIES");
#else
	set_termbudget_file_paths();
#endif

	if (verify_files_exist() == -1) {
		exit(1);
	}

	if (verify_flag) {
		assert(record_len_verification());
		corrected = verify_categories_exist_in_budget();
	}

	if (debug_flag && verify_flag) {
		printf("Corrected %d records\n", corrected);
		printf("Press enter to continue");
		getc(stdin);
	}

	if (!cli_flag) {
		stdscr = nc_init_stdscr();
		signal(SIGWINCH, catch_sigwinch); 
		flag = 0;
		while (flag == 0) {
			flag = ncurses_main_menu(stdscr);
		}
	} else {
		while (1) {
			cli_main_menu();
		}
	}

#if defined(NCURSES_VERSION_MAJOR) && defined(NCURSES_VERSION_MINOR) && ((NCURSES_VERSION_MAJOR == 6) && (NCURSES_VERSION_MINOR >= 1))
	reset_color_pairs();
#endif // Ncurses version check

	endwin();
	return 0;
}
