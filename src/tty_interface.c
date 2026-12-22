#include <ctype.h>
#include <langinfo.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "match.h"
#include "tty_interface.h"
#include "../config.h"

static int isprint_unicode(char c) {
	return isprint(c) || c & (1 << 7);
}

static int is_boundary(char c) {
	return ~c & (1 << 7) || c & (1 << 6);
}

/*
 * Terminal columns (0, 1 or 2) of the UTF-8 character at s; its byte length goes to *len.
 * Uses a table instead of wcwidth() so that it also works when LANG is unset. Malformed
 * bytes take one column, and the length never runs past the terminating NUL.
 */
static unsigned utf8_char_columns(const char *s, size_t *len) {
	static const struct {
		unsigned long first, last;
		unsigned columns;
	} ranges[] = {
		{0x0300, 0x036f, 0},   /* combining diacritics */
		{0x1100, 0x115f, 2},   /* Hangul Jamo */
		{0x200b, 0x200f, 0},   /* zero width space, joiners, marks */
		{0x20d0, 0x20ff, 0},   /* combining marks for symbols */
		{0x231a, 0x231b, 2},   {0x23e9, 0x23ec, 2},   {0x23f0, 0x23f0, 2},
		{0x23f3, 0x23f3, 2},   {0x25fd, 0x25fe, 2},   {0x2614, 0x2615, 2},
		{0x2648, 0x2653, 2},   {0x267f, 0x267f, 2},   {0x2693, 0x2693, 2},
		{0x26a1, 0x26a1, 2},   {0x26aa, 0x26ab, 2},   {0x26bd, 0x26be, 2},
		{0x26c4, 0x26c5, 2},   {0x26ce, 0x26ce, 2},   {0x26d4, 0x26d4, 2},
		{0x26ea, 0x26ea, 2},   {0x26f2, 0x26f3, 2},   {0x26f5, 0x26f5, 2},
		{0x26fa, 0x26fa, 2},   {0x26fd, 0x26fd, 2},   {0x2705, 0x2705, 2},
		{0x270a, 0x270b, 2},   {0x2728, 0x2728, 2},   {0x274c, 0x274c, 2},
		{0x274e, 0x274e, 2},   {0x2753, 0x2755, 2},   {0x2757, 0x2757, 2},
		{0x2795, 0x2797, 2},   {0x27b0, 0x27b0, 2},   {0x27bf, 0x27bf, 2},
		{0x2b1b, 0x2b1c, 2},   {0x2b50, 0x2b50, 2},   {0x2b55, 0x2b55, 2},
		{0x2e80, 0x3029, 2},   /* CJK radicals, punctuation */
		{0x302a, 0x302d, 0},   /* ideographic tone marks */
		{0x302e, 0x303e, 2},   /* CJK punctuation */
		{0x3041, 0x3098, 2},   /* Hiragana */
		{0x3099, 0x309a, 0},   /* combining (semi-)voiced sound marks */
		{0x309b, 0x4dbf, 2},   /* Katakana, CJK symbols, extension A */
		{0x4e00, 0xa4cf, 2},   /* CJK ideographs, Yi */
		{0xa960, 0xa97f, 2},   /* Hangul Jamo extended A */
		{0xac00, 0xd7a3, 2},   /* Hangul syllables */
		{0xf900, 0xfaff, 2},   /* CJK compatibility ideographs */
		{0xfe00, 0xfe0f, 0},   /* variation selectors */
		{0xfe10, 0xfe19, 2},   /* vertical forms */
		{0xfe20, 0xfe2f, 0},   /* combining half marks */
		{0xfe30, 0xfe6f, 2},   /* CJK compatibility and small forms */
		{0xff01, 0xff60, 2},   /* fullwidth forms */
		{0xffe0, 0xffe6, 2},   /* fullwidth signs */
		{0x1f004, 0x1f004, 2}, {0x1f0cf, 0x1f0cf, 2}, {0x1f18e, 0x1f18e, 2},
		{0x1f191, 0x1f19a, 2}, {0x1f200, 0x1f320, 2}, {0x1f32d, 0x1f335, 2},
		{0x1f337, 0x1f37c, 2}, {0x1f37e, 0x1f393, 2}, {0x1f3a0, 0x1f3ca, 2},
		{0x1f3cf, 0x1f3d3, 2}, {0x1f3e0, 0x1f3f0, 2}, {0x1f3f4, 0x1f3f4, 2},
		{0x1f3f8, 0x1f43e, 2}, {0x1f440, 0x1f440, 2}, {0x1f442, 0x1f4fc, 2},
		{0x1f4ff, 0x1f53d, 2}, {0x1f54b, 0x1f54e, 2}, {0x1f550, 0x1f567, 2},
		{0x1f57a, 0x1f57a, 2}, {0x1f595, 0x1f596, 2}, {0x1f5a4, 0x1f5a4, 2},
		{0x1f5fb, 0x1f64f, 2}, {0x1f680, 0x1f6c5, 2}, {0x1f6cc, 0x1f6cc, 2},
		{0x1f6d0, 0x1f6d2, 2}, {0x1f6d5, 0x1f6d7, 2}, {0x1f6dc, 0x1f6df, 2},
		{0x1f6eb, 0x1f6ec, 2}, {0x1f6f4, 0x1f6fc, 2}, {0x1f7e0, 0x1f7eb, 2},
		{0x1f90c, 0x1f93a, 2}, {0x1f93c, 0x1f945, 2}, {0x1f947, 0x1f9ff, 2},
		{0x1fa70, 0x1faff, 2},
		{0x20000, 0x3fffd, 2}, /* CJK extensions B and later */
	};
	const unsigned char *u = (const unsigned char *)s;
	size_t n = u[0] >= 0xf0 ? 4 : u[0] >= 0xe0 ? 3 : u[0] >= 0xc0 ? 2 : 1;
	unsigned long cp = n == 1 ? u[0] : u[0] & (0xffu >> (n + 1));

	for (size_t i = 1; i < n; i++) {
		if ((u[i] & 0xc0) != 0x80) {
			*len = i;
			return 1;
		}
		cp = (cp << 6) | (u[i] & 0x3f);
	}
	*len = n;
	for (size_t i = 0; i < sizeof ranges / sizeof ranges[0] && cp >= ranges[i].first; i++) {
		if (cp <= ranges[i].last)
			return ranges[i].columns;
	}
	return 1;
}

/* Terminal columns taken by *s, skipping CSI "\033[ ... @" through "~" (colors, etc.). */
static size_t tty_str_vis_columns(const char *s) {
	size_t w = 0;
	for (size_t i = 0; s[i];) {
		if ((unsigned char)s[i] == '\x1b' && s[i + 1] == '[') {
			i += 2;
			while (s[i] != '\0' && (s[i] < '@' || s[i] > '~'))
				i++;
			if (s[i] != '\0')
				i++;
			continue;
		}
		if ((unsigned char)s[i] < 0x20u && s[i] != '\t') {
			i++;
			continue;
		}
		if (s[i] == '\t') {
			w += 8 - (w % 8);
			i++;
			continue;
		}
		if (((unsigned char)s[i] & 0xc0) == 0x80) {
			i++;
			continue;
		}
		size_t len;
		w += utf8_char_columns(&s[i], &len);
		i += len;
	}
	return w;
}

static void fputs_prompt_query(tty_t *tty, const options_t *opt, const char *prompt, const char *query) {
	if (opt->color_sgr_prompt[0]) {
		fputs(opt->color_sgr_prompt, tty->fout);
		tty_invalidate_fg(tty);
	}
	fputs(prompt, tty->fout);
	if (opt->color_sgr_prompt[0]) {
		if (opt->color_sgr_fg[0]) {
			fputs(opt->color_sgr_fg, tty->fout);
			tty_invalidate_fg(tty);
		} else {
			tty_setfg(tty, TTY_COLOR_NORMAL);
		}
	}
	if (opt->color_sgr_query[0]) {
		fputs(opt->color_sgr_query, tty->fout);
		tty_invalidate_fg(tty);
	}
	fputs(query, tty->fout);
	if (opt->color_sgr_query[0]) {
		fputs("\033[22m", tty->fout);
		tty_invalidate_fg(tty);
	}
}

/* Byte length of longest prefix of s whose visible width (CSI skipped) is <= maxcol. */
static size_t tty_str_vis_prefix_bytes(const char *s, size_t maxcol) {
	size_t w = 0;
	size_t i = 0;
	while (s[i]) {
		if ((unsigned char)s[i] == '\x1b' && s[i + 1] == '[') {
			i += 2;
			while (s[i] != '\0' && (s[i] < '@' || s[i] > '~'))
				i++;
			if (s[i] != '\0')
				i++;
			continue;
		}
		if ((unsigned char)s[i] < 0x20u && s[i] != '\t') {
			i++;
			continue;
		}
		if (s[i] == '\t') {
			size_t tw = 8 - (w % 8);
			if (w + tw > maxcol)
				return i;
			w += tw;
			i++;
			continue;
		}
		if (((unsigned char)s[i] & 0xc0) == 0x80) {
			i++;
			continue;
		}
		size_t len;
		size_t columns = utf8_char_columns(&s[i], &len);
		if (w + columns > maxcol)
			return i;
		w += columns;
		i += len;
	}
	return i;
}

/* Visible width of a choice row (same rules as draw_match: newlines count as one column). */
static unsigned choice_row_vis_width(const char *choice) {
	unsigned v = 0;
	for (size_t i = 0, len; choice[i] != '\0'; i += len) {
		if (is_boundary(choice[i]))
			v += utf8_char_columns(&choice[i], &len);
		else
			len = 1; /* stray continuation byte */
	}
	return v;
}

/* Largest byte index `cut` such that prefix choice[0..cut) has visible width <= max_vis. */
static size_t choice_row_vis_prefix_cut(const char *choice, unsigned max_vis) {
	if (max_vis == 0)
		return 0;
	unsigned v = 0;
	size_t i = 0;
	for (size_t len; choice[i] != '\0'; i += len) {
		if (!is_boundary(choice[i])) {
			len = 1; /* stray continuation byte */
			continue;
		}
		unsigned columns = utf8_char_columns(&choice[i], &len);
		if (v + columns > max_vis)
			break;
		v += columns;
	}
	return i;
}

static void restore_after_info_color(tty_t *tty, const options_t *opt) {
	if (!opt->color_sgr_info[0])
		return;
	if (opt->color_sgr_fg[0]) {
		fputs(opt->color_sgr_fg, tty->fout);
		tty_invalidate_fg(tty);
	} else {
		tty_setfg(tty, TTY_COLOR_NORMAL);
	}
}

static void print_prompt_info_suffix(tty_t *tty, const options_t *options, const choices_t *choices) {
	if (options->info_mode != FZY_INFO_INLINE)
		return;
	if (options->color_sgr_info[0]) {
		fputs(options->color_sgr_info, tty->fout);
		tty_invalidate_fg(tty);
	}
	tty_printf(tty, " < %lu/%lu", (unsigned long)choices->available,
		   (unsigned long)choices->size);
	if (options->color_sgr_info[0])
		restore_after_info_color(tty, options);
}

static const char *g_border_tl;
static const char *g_border_tr;
static const char *g_border_bl;
static const char *g_border_br;
static const char *g_border_h;
static const char *g_border_v;

/* True only for terminals that cannot render UTF-8 box drawing. */
static int border_term_blocks_unicode(void) {
	const char *term = getenv("TERM");
	if (!term || !*term)
		return 0;
	return !strcmp(term, "dumb") || !strcmp(term, "unknown");
}

/* nl_langinfo(CODESET) spelling varies (UTF-8, UTF8, utf8, …). */
static int locale_codeset_is_utf8(void) {
	const char *cs = nl_langinfo(CODESET);
	if (!cs || !*cs)
		return 0;
	char norm[48];
	size_t j = 0;
	for (size_t i = 0; cs[i] && j + 1 < sizeof norm; i++) {
		unsigned c = (unsigned char)cs[i];
		if (c != '-' && c != '_')
			norm[j++] = (char)tolower(c);
	}
	norm[j] = '\0';
	return strcmp(norm, "utf8") == 0;
}

/* LANG / LC_* may still say UTF-8 while nl_langinfo is narrow on some setups. */
static int env_locale_vars_hint_utf8(void) {
	static const char *vars[] = {"LC_ALL", "LC_CTYPE", "LANG"};
	for (size_t i = 0; i < sizeof vars / sizeof vars[0]; i++) {
		const char *v = getenv(vars[i]);
		if (!v || !*v)
			continue;
		if (strcasestr(v, "utf-8") || strcasestr(v, ".utf8"))
			return 1;
	}
	return 0;
}

/*
 * Without LANG, setlocale(LC_ALL,"") often leaves CODESET as US-ASCII even though the
 * terminal emulator is UTF-8. Prefer box-drawing for common modern TERM values.
 */
static int border_term_suggests_utf8_capable(void) {
	const char *t = getenv("TERM");
	if (!t || !*t)
		return 1;
	if (strncasecmp(t, "xterm", 5) == 0)
		return 1;
	if (strncasecmp(t, "alacritty", 9) == 0)
		return 1;
	if (strncasecmp(t, "wezterm", 7) == 0)
		return 1;
	if (strncasecmp(t, "rxvt", 4) == 0)
		return 1;
	if (strncasecmp(t, "screen", 6) == 0)
		return 1;
	if (strncasecmp(t, "tmux", 4) == 0)
		return 1;
	if (strncasecmp(t, "ghostty", 7) == 0)
		return 1;
	if (strncasecmp(t, "foot", 4) == 0)
		return 1;
	if (strncasecmp(t, "konsole", 7) == 0)
		return 1;
	if (strncasecmp(t, "gnome", 5) == 0 || strncasecmp(t, "vte", 3) == 0)
		return 1;
	if (strstr(t, "256color") != NULL || strcasestr(t, "truecolor") != NULL)
		return 1;
	return 0;
}

static int border_use_unicode_box_drawing(void) {
	if (border_term_blocks_unicode())
		return 0;
	if (locale_codeset_is_utf8())
		return 1;
	if (env_locale_vars_hint_utf8())
		return 1;
	return border_term_suggests_utf8_capable();
}

static void border_update_glyphs(void) {
	if (border_use_unicode_box_drawing()) {
		g_border_tl = "\xe2\x94\x8c";
		g_border_tr = "\xe2\x94\x90";
		g_border_bl = "\xe2\x94\x94";
		g_border_br = "\xe2\x94\x98";
		g_border_h  = "\xe2\x94\x80";
		g_border_v  = "\xe2\x94\x82";
	} else {
		/* US-ASCII-style locale and a TERM we do not treat as UTF-8-capable. */
		g_border_tl = g_border_tr = g_border_bl = g_border_br = "+";
		g_border_h = "-";
		g_border_v = "|";
	}
}

static int has_ui_border(const tty_t *tty, const options_t *opt) {
	return opt->border && tty_getwidth((tty_t *)tty) >= 5;
}

static void inner_colors(tty_t *tty, const options_t *opt) {
	tty_setnormal(tty);
	if (opt->color_sgr_bg[0])
		fputs(opt->color_sgr_bg, tty->fout);
	if (opt->color_sgr_fg[0])
		fputs(opt->color_sgr_fg, tty->fout);
}

/* One space between left border and inner column; inner_colors first so bg fills padding. */
static void border_inner_pad(tty_t *tty, const options_t *opt) {
	if (!has_ui_border(tty, opt))
		return;
	tty_setnowrap(tty);
	tty_setcol(tty, 1);
	inner_colors(tty, opt);
	fputc(' ', tty->fout);
	tty_setcol(tty, 2);
}

static void draw_border_horizontal(tty_t *tty, const options_t *opt, int bottom) {
	size_t w = tty_getwidth(tty);
	tty_setnormal(tty);
	tty_setcol(tty, 0);
	if (w == 0)
		return;
	if (w < 2)
		return;
	if (opt->color_sgr_bg[0])
		fputs(opt->color_sgr_bg, tty->fout);
	fputs(opt->color_sgr_border, tty->fout);
	fputs(bottom ? g_border_bl : g_border_tl, tty->fout);

	const char *lab =
	    (!bottom && opt->border_label && opt->border_label[0]) ? opt->border_label : NULL;
	size_t inner = w - 2;

	if (lab && inner > 0) {
		size_t n = tty_str_vis_prefix_bytes(lab, inner);
		char buf[1024];
		if (n >= sizeof buf)
			n = sizeof buf - 1;
		memcpy(buf, lab, n);
		buf[n] = '\0';
		size_t labvis = tty_str_vis_columns(buf);
		size_t left = (inner > labvis) ? (inner - labvis) / 2 : 0;
		size_t right = inner - left - labvis;
		for (size_t i = 0; i < left; i++)
			fputs(g_border_h, tty->fout);
		tty_setnormal(tty);
		if (opt->color_sgr_bg[0])
			fputs(opt->color_sgr_bg, tty->fout);
		if (opt->color_sgr_label[0]) {
			fputs(opt->color_sgr_label, tty->fout);
			tty_invalidate_fg(tty);
		} else if (opt->color_sgr_fg[0]) {
			fputs(opt->color_sgr_fg, tty->fout);
			tty_invalidate_fg(tty);
		} else {
			tty_setfg(tty, TTY_COLOR_NORMAL);
		}
		(void)fwrite(buf, 1, n, tty->fout);
		fputs(opt->color_sgr_border, tty->fout);
		if (opt->color_sgr_bg[0])
			fputs(opt->color_sgr_bg, tty->fout);
		for (size_t i = 0; i < right; i++)
			fputs(g_border_h, tty->fout);
	} else {
		for (size_t i = 0; i + 2 < w; i++)
			fputs(g_border_h, tty->fout);
	}
	fputs(bottom ? g_border_br : g_border_tr, tty->fout);
	tty_setnormal(tty);
}

static void border_left(tty_t *tty, const options_t *opt) {
	if (!has_ui_border(tty, opt))
		return;
	tty_setcol(tty, 0);
	tty_setnormal(tty);
	if (opt->color_sgr_bg[0])
		fputs(opt->color_sgr_bg, tty->fout);
	fputs(opt->color_sgr_border, tty->fout);
	fputs(g_border_v, tty->fout);
}

static void border_right(tty_t *tty, const options_t *opt) {
	if (!has_ui_border(tty, opt))
		return;
	size_t w = tty_getwidth(tty);
	if (w < 5)
		return;
	tty_setcol(tty, (int)w - 2);
	tty_setnormal(tty);
	if (opt->color_sgr_bg[0])
		fputs(opt->color_sgr_bg, tty->fout);
	if (opt->color_sgr_fg[0])
		fputs(opt->color_sgr_fg, tty->fout);
	fputc(' ', tty->fout);
	tty_setcol(tty, (int)w - 1);
	if (opt->color_sgr_bg[0])
		fputs(opt->color_sgr_bg, tty->fout);
	fputs(opt->color_sgr_border, tty->fout);
	fputs(g_border_v, tty->fout);
	tty_setnormal(tty);
}

static void clear(tty_interface_t *state) {
	tty_t *tty = state->tty;
	options_t *options = state->options;

	tty_getwinsz(tty);
	tty_setcol(tty, 0);
	if (has_ui_border(tty, options)) {
		tty_moveup(tty, 1);
		tty_setcol(tty, 0);
	}
	size_t line = 0;
	unsigned int nclear = options->num_lines + (options->show_info ? 1 : 0) +
			      (options->info_mode == FZY_INFO_DEFAULT ? 1 : 0);
	if (options->header)
		nclear++;
	if (has_ui_border(tty, options))
		nclear += 2;
	while (line++ < nclear) {
		tty_newline(tty);
	}
	tty_clearline(tty);
	if (options->num_lines > 0) {
		tty_moveup(tty, line - 1);
	}
	tty_flush(tty);
}

static void draw_match(tty_interface_t *state, const char *choice, int selected, int max_vis_cols) {
	tty_t *tty = state->tty;
	options_t *options = state->options;
	char *search = state->last_search;

	int n = strlen(search);
	size_t positions[MATCH_MAX_LEN];
	for (int i = 0; i < n + 1 && i < MATCH_MAX_LEN; i++)
		positions[i] = -1;

	score_t score = match_positions(search, choice, &positions[0]);

	int col = 0;

	if (selected && (options->color_sgr_cursorline_bg[0] || options->color_sgr_cursorline_fg[0])) {
		tty_setnormal(tty);
		if (options->color_sgr_cursorline_bg[0])
			fputs(options->color_sgr_cursorline_bg, tty->fout);
		if (options->color_sgr_cursorline_fg[0])
			fputs(options->color_sgr_cursorline_fg, tty->fout);
		tty_invalidate_fg(tty);
	}

	if (options->show_scores) {
		if (score == SCORE_MIN) {
			tty_printf(tty, "(     ) ");
		} else {
			tty_printf(tty, "(%5.2f) ", score);
		}
		col = 8;
	}

	if (selected && !(options->color_sgr_cursorline_bg[0] || options->color_sgr_cursorline_fg[0])) {
#ifdef TTY_SELECTION_UNDERLINE
		tty_setunderline(tty);
#else
		tty_setinvert(tty);
#endif
	}

	size_t cut = strlen(choice);
	int ellipsis = 0;
	unsigned budget_choice = 0;
	if (max_vis_cols < INT_MAX && col < max_vis_cols) {
		budget_choice = (unsigned)(max_vis_cols - col);
		unsigned fullw = choice_row_vis_width(choice);
		if (fullw > budget_choice) {
			ellipsis = 1;
			unsigned target = budget_choice > 2u ? budget_choice - 2u : 0u;
			cut = choice_row_vis_prefix_cut(choice, target);
		}
	}

	tty_setnowrap(tty);
	for (size_t i = 0, p = 0; i < cut && choice[i] != '\0'; i++) {
		int highlight = positions[p] == i;
		if (highlight)
			p++;
		if (!is_boundary(choice[i])) {
			/* Never put an escape sequence in the middle of a UTF-8 character. */
		} else if (highlight) {
			tty_setfg(tty, TTY_COLOR_HIGHLIGHT);
		} else {
			if (selected && (options->color_sgr_cursorline_bg[0] || options->color_sgr_cursorline_fg[0])) {
				if (options->color_sgr_cursorline_fg[0])
					fputs(options->color_sgr_cursorline_fg, tty->fout);
				tty_invalidate_fg(tty);
			} else if (options->color_sgr_fg[0]) {
				fputs(options->color_sgr_fg, tty->fout);
				tty_invalidate_fg(tty);
			} else {
				tty_setfg(tty, TTY_COLOR_NORMAL);
			}
		}
		if (choice[i] == '\n') {
			tty_putc(tty, ' ');
		} else {
			tty_printf(tty, "%c", choice[i]);
		}
		if (is_boundary(choice[i])) {
			size_t len;
			col += (int)utf8_char_columns(&choice[i], &len);
		}
	}
	if (ellipsis) {
		if (selected && (options->color_sgr_cursorline_bg[0] || options->color_sgr_cursorline_fg[0])) {
			if (options->color_sgr_cursorline_fg[0])
				fputs(options->color_sgr_cursorline_fg, tty->fout);
			tty_invalidate_fg(tty);
		} else if (options->color_sgr_fg[0]) {
			fputs(options->color_sgr_fg, tty->fout);
			tty_invalidate_fg(tty);
		} else {
			tty_setfg(tty, TTY_COLOR_NORMAL);
		}
		if (budget_choice >= 2u)
			tty_printf(tty, "..");
		else if (budget_choice == 1u)
			tty_putc(tty, '.');
		if (budget_choice >= 2u)
			col += 2;
		else if (budget_choice == 1u)
			col += 1;
	}

	/* Extend cursorline through the full inner width (up to right padding / border). */
	unsigned fill_end;
	if (max_vis_cols < INT_MAX)
		fill_end = (unsigned)max_vis_cols;
	else
		fill_end = (unsigned)tty_getwidth(tty);
	if (selected && (options->color_sgr_cursorline_bg[0] || options->color_sgr_cursorline_fg[0])) {
		if ((unsigned)col < fill_end) {
			tty_setnormal(tty);
			if (options->color_sgr_cursorline_bg[0])
				fputs(options->color_sgr_cursorline_bg, tty->fout);
			if (options->color_sgr_cursorline_fg[0])
				fputs(options->color_sgr_cursorline_fg, tty->fout);
			tty_invalidate_fg(tty);
			for (; (unsigned)col < fill_end; col++)
				tty_putc(tty, ' ');
		}
	} else if (selected) {
		if ((unsigned)col < fill_end) {
			for (; (unsigned)col < fill_end; col++)
				tty_putc(tty, ' ');
		}
	}
	/* Only wrap again after the fill, so a misjudged width cannot spill onto the next row. */
	tty_setwrap(tty);

	tty_setnormal(tty);
	if (options->color_sgr_bg[0])
		fputs(options->color_sgr_bg, tty->fout);
	if (options->color_sgr_fg[0])
		fputs(options->color_sgr_fg, tty->fout);
}

static void draw_match_stats_line(tty_t *tty, const options_t *options, const choices_t *choices,
				  int bordered, int bracketed) {
	tty_printf(tty, "\n");
	tty_setnormal(tty);
	border_left(tty, options);
	if (bordered)
		border_inner_pad(tty, options);
	else
		inner_colors(tty, options);
	unsigned long av = (unsigned long)choices->available;
	unsigned long sz = (unsigned long)choices->size;
	if (options->color_sgr_info[0]) {
		fputs(options->color_sgr_info, tty->fout);
		tty_invalidate_fg(tty);
	}
	if (bracketed)
		tty_printf(tty, "[%lu/%lu]", av, sz);
	else
		tty_printf(tty, "%lu/%lu", av, sz);
	if (options->color_sgr_info[0])
		restore_after_info_color(tty, options);
	tty_clearline(tty);
	border_right(tty, options);
	if (bordered)
		tty_setwrap(tty);
}

static void print_prompt_info_inline_right(tty_t *tty, const options_t *options,
					   const choices_t *choices, const char *query, int bordered) {
	char buf[40];
	int n = snprintf(buf, sizeof buf, "%lu/%lu", (unsigned long)choices->available,
			 (unsigned long)choices->size);
	if (n <= 0 || n >= (int)sizeof buf)
		return;
	size_t W = tty_getwidth(tty);
	int inner_lo = 0;
	int inner_cols = (int)W;
	if (bordered && (int)W >= 5) {
		inner_lo = 2;
		inner_cols = (int)W - 4;
	}
	size_t vis_used = tty_str_vis_columns(options->prompt) + tty_str_vis_columns(query);
	int right = inner_lo + inner_cols - n;
	int col = right;
	if (inner_lo + (int)vis_used > col)
		col = inner_lo + (int)vis_used;
	if (col + n > inner_lo + inner_cols)
		col = inner_lo + inner_cols - n;
	if (col < inner_lo)
		col = inner_lo;
	inner_colors(tty, options);
	tty_setnowrap(tty);
	tty_setcol(tty, col);
	if (options->color_sgr_info[0]) {
		fputs(options->color_sgr_info, tty->fout);
		tty_invalidate_fg(tty);
	}
	tty_printf(tty, "%s", buf);
	if (options->color_sgr_info[0])
		restore_after_info_color(tty, options);
}

static void draw(tty_interface_t *state) {
	tty_t *tty = state->tty;
	choices_t *choices = state->choices;
	options_t *options = state->options;

	tty_getwinsz(tty);

	if (options->border)
		border_update_glyphs();

	if (!options->lines_user_set) {
		unsigned int tty_h = (unsigned int)tty_getheight(tty);
		unsigned int adj  = 1;
		if (options->show_info)
			adj++;
		if (options->info_mode == FZY_INFO_DEFAULT)
			adj++;
		if (options->header)
			adj++;
		if (options->border && tty_getwidth(tty) >= 5)
			adj += 2;
		if (tty_h > adj)
			options->num_lines = tty_h - adj;
		else
			options->num_lines = 1;
		if (options->num_lines > choices->size)
			options->num_lines = (unsigned int)choices->size;
		if (options->num_lines < 1u)
			options->num_lines = 1;
	}

	unsigned int num_lines = options->num_lines;
	size_t start = 0;
	size_t current_selection = choices->selection;
	if (current_selection + options->scrolloff >= num_lines) {
		start = current_selection + options->scrolloff - num_lines + 1;
		size_t available = choices_available(choices);
		if (start + num_lines >= available && available > 0) {
			start = available - num_lines;
		}
	}

	const int bordered = has_ui_border(tty, options);
	const int inner_cols = bordered ? (int)tty_getwidth(tty) - 4 : INT_MAX;

	if (bordered) {
		if (!state->border_first_draw)
			tty_moveup(tty, 1);
		draw_border_horizontal(tty, options, 0);
		tty_printf(tty, "\n");
	}

	tty_setnormal(tty);
	border_left(tty, options);
	if (bordered)
		border_inner_pad(tty, options);
	else
		inner_colors(tty, options);
	fputs_prompt_query(tty, options, options->prompt, state->search);
	if (options->info_mode == FZY_INFO_INLINE) {
		inner_colors(tty, options);
		print_prompt_info_suffix(tty, options, choices);
	} else if (options->info_mode == FZY_INFO_INLINE_RIGHT) {
		print_prompt_info_inline_right(tty, options, choices, state->search, bordered);
	}
	tty_clearline(tty);
	border_right(tty, options);
	if (bordered)
		tty_setwrap(tty);

	if (options->info_mode == FZY_INFO_DEFAULT)
		draw_match_stats_line(tty, options, choices, bordered, 0);

	if (options->header) {
		tty_printf(tty, "\n");
		tty_setnormal(tty);
		border_left(tty, options);
		if (bordered)
			border_inner_pad(tty, options);
		else
			inner_colors(tty, options);
		if (options->color_sgr_header[0]) {
			fputs(options->color_sgr_header, tty->fout);
			tty_invalidate_fg(tty);
		}
		tty_printf(tty, "%s", options->header);
		if (options->color_sgr_header[0]) {
			if (options->color_sgr_fg[0]) {
				fputs(options->color_sgr_fg, tty->fout);
				tty_invalidate_fg(tty);
			} else {
				tty_setfg(tty, TTY_COLOR_NORMAL);
			}
		}
		tty_clearline(tty);
		border_right(tty, options);
		if (bordered)
			tty_setwrap(tty);
	}

	if (options->show_info)
		draw_match_stats_line(tty, options, choices, bordered, 1);

	for (size_t i = start; i < start + num_lines; i++) {
		tty_printf(tty, "\n");
		tty_setnormal(tty);
		border_left(tty, options);
		if (bordered)
			border_inner_pad(tty, options);
		else
			inner_colors(tty, options);
		tty_clearline(tty);
		const char *choice = choices_get(choices, i);
		if (choice)
			draw_match(state, choice, i == choices->selection, inner_cols);
		border_right(tty, options);
		if (bordered)
			tty_setwrap(tty);
	}

	if (bordered) {
		tty_printf(tty, "\n");
		draw_border_horizontal(tty, options, 1);
	}

	{
		unsigned int above_list = (options->header ? 1 : 0) + (options->show_info ? 1 : 0) +
					  (options->info_mode == FZY_INFO_DEFAULT ? 1 : 0);
		unsigned int move = num_lines + above_list;
		if (bordered)
			move++;
		if (move)
			tty_moveup(tty, move);
	}

	tty_setnormal(tty);
	tty_setcol(tty, 0);
	border_left(tty, options);
	if (bordered)
		border_inner_pad(tty, options);
	else
		inner_colors(tty, options);
	/* Redraw prompt+query once from the inner column: cursor-only motion leaves some
	 * terminals with a corrupted line; reprinting after EL avoids duplicate full lines
	 * (--info=inline / --info=inline-right) and stray characters (plain prompt). */
	tty_clearline(tty);
	fputs_prompt_query(tty, options, options->prompt, state->search);
	if (options->info_mode == FZY_INFO_INLINE) {
		inner_colors(tty, options);
		print_prompt_info_suffix(tty, options, choices);
	} else if (options->info_mode == FZY_INFO_INLINE_RIGHT) {
		print_prompt_info_inline_right(tty, options, choices, state->search, bordered);
	}
	if (bordered)
		border_right(tty, options);
	{
		int base = bordered ? 2 : 0;
		int col = base + (int)tty_str_vis_columns(options->prompt);
		size_t len = strlen(state->search);
		size_t c = state->cursor;
		if (c > len)
			c = len;
		if (c > SEARCH_SIZE_MAX)
			c = SEARCH_SIZE_MAX;
		if (c > 0) {
			char save = state->search[c];
			state->search[c] = '\0';
			col += (int)tty_str_vis_columns(state->search);
			state->search[c] = save;
		}
		tty_setcol(tty, col);
	}
	if (bordered)
		tty_setwrap(tty);
	tty_flush(tty);

	if (bordered)
		state->border_first_draw = 0;
}

static void update_search(tty_interface_t *state) {
	choices_search(state->choices, state->search);
	strcpy(state->last_search, state->search);
}

static void update_state(tty_interface_t *state) {
	if (strcmp(state->last_search, state->search)) {
		update_search(state);
		draw(state);
	}
}

static void action_emit(tty_interface_t *state) {
	update_state(state);

	/* Reset the tty as close as possible to the previous state */
	clear(state);

	/* ttyout should be flushed before outputting on stdout */
	tty_close(state->tty);

	const char *selection = choices_get(state->choices, state->choices->selection);
	if (selection) {
		/* output the selected result */
		printf("%s\n", selection);
	} else {
		/* No match, output the query instead */
		printf("%s\n", state->search);
	}

	state->exit = EXIT_SUCCESS;
}

static void action_del_char(tty_interface_t *state) {
	size_t length = strlen(state->search);
	if (state->cursor == 0) {
		return;
	}
	size_t original_cursor = state->cursor;

	do {
		state->cursor--;
	} while (!is_boundary(state->search[state->cursor]) && state->cursor);

	memmove(&state->search[state->cursor], &state->search[original_cursor], length - original_cursor + 1);
}

static void action_del_word(tty_interface_t *state) {
	size_t original_cursor = state->cursor;
	size_t cursor = state->cursor;

	while (cursor && isspace(state->search[cursor - 1]))
		cursor--;

	while (cursor && !isspace(state->search[cursor - 1]))
		cursor--;

	memmove(&state->search[cursor], &state->search[original_cursor], strlen(state->search) - original_cursor + 1);
	state->cursor = cursor;
}

static void action_del_all(tty_interface_t *state) {
	memmove(state->search, &state->search[state->cursor], strlen(state->search) - state->cursor + 1);
	state->cursor = 0;
}

static void action_prev(tty_interface_t *state) {
	update_state(state);
	choices_prev(state->choices);
}

static void action_ignore(tty_interface_t *state) {
	(void)state;
}

static void action_next(tty_interface_t *state) {
	update_state(state);
	choices_next(state->choices);
}

static void action_left(tty_interface_t *state) {
	if (state->cursor > 0) {
		state->cursor--;
		while (!is_boundary(state->search[state->cursor]) && state->cursor)
			state->cursor--;
	}
}

static void action_right(tty_interface_t *state) {
	if (state->cursor < strlen(state->search)) {
		state->cursor++;
		while (!is_boundary(state->search[state->cursor]))
			state->cursor++;
	}
}

static void action_beginning(tty_interface_t *state) {
	state->cursor = 0;
}

static void action_end(tty_interface_t *state) {
	state->cursor = strlen(state->search);
}

static void action_pageup(tty_interface_t *state) {
	update_state(state);
	for (size_t i = 0; i < state->options->num_lines && state->choices->selection > 0; i++)
		choices_prev(state->choices);
}

static void action_pagedown(tty_interface_t *state) {
	update_state(state);
	for (size_t i = 0; i < state->options->num_lines && state->choices->selection < state->choices->available - 1; i++)
		choices_next(state->choices);
}

static void action_autocomplete(tty_interface_t *state) {
	update_state(state);
	const char *current_selection = choices_get(state->choices, state->choices->selection);
	if (current_selection) {
		strncpy(state->search, choices_get(state->choices, state->choices->selection), SEARCH_SIZE_MAX);
		state->cursor = strlen(state->search);
	}
}

static void action_exit(tty_interface_t *state) {
	clear(state);
	tty_close(state->tty);

	state->exit = EXIT_FAILURE;
}

static void append_search(tty_interface_t *state, char ch) {
	char *search = state->search;
	size_t search_size = strlen(search);
	if (search_size < SEARCH_SIZE_MAX) {
		memmove(&search[state->cursor+1], &search[state->cursor], search_size - state->cursor + 1);
		search[state->cursor] = ch;

		state->cursor++;
	}
}

void tty_interface_init(tty_interface_t *state, tty_t *tty, choices_t *choices, options_t *options) {
	state->tty = tty;
	state->choices = choices;
	state->options = options;
	state->ambiguous_key_pending = 0;
	state->border_first_draw  = 1;

	strcpy(state->input, "");
	strcpy(state->search, "");
	strcpy(state->last_search, "");

	state->exit = -1;

	if (options->init_search)
		strncpy(state->search, options->init_search, SEARCH_SIZE_MAX);

	state->cursor = strlen(state->search);

	update_search(state);
}

typedef struct {
	const char *key;
	void (*action)(tty_interface_t *);
} keybinding_t;

#define KEY_CTRL(key) ((const char[]){((key) - ('@')), '\0'})

static const keybinding_t keybindings[] = {{"\x1b", action_exit},       /* ESC */
					   {"\x7f", action_del_char},	/* DEL */

					   {KEY_CTRL('H'), action_del_char}, /* Backspace (C-H) */
					   {KEY_CTRL('W'), action_del_word}, /* C-W */
					   {KEY_CTRL('U'), action_del_all},  /* C-U */
					   {KEY_CTRL('I'), action_autocomplete}, /* TAB (C-I ) */
					   {KEY_CTRL('C'), action_exit},	 /* C-C */
					   {KEY_CTRL('D'), action_exit},	 /* C-D */
					   {KEY_CTRL('G'), action_exit},	 /* C-G */
					   {KEY_CTRL('M'), action_emit},	 /* CR */
					   {KEY_CTRL('P'), action_prev},	 /* C-P */
					   {KEY_CTRL('N'), action_next},	 /* C-N */
					   {KEY_CTRL('K'), action_prev},	 /* C-K */
					   {KEY_CTRL('J'), action_next},	 /* C-J */
					   {KEY_CTRL('A'), action_beginning},    /* C-A */
					   {KEY_CTRL('E'), action_end},		 /* C-E */

					   {"\x1bOD", action_left}, /* LEFT */
					   {"\x1b[D", action_left}, /* LEFT */
					   {"\x1bOC", action_right}, /* RIGHT */
					   {"\x1b[C", action_right}, /* RIGHT */
					   {"\x1b[1~", action_beginning}, /* HOME */
					   {"\x1b[H", action_beginning}, /* HOME */
					   {"\x1b[4~", action_end}, /* END */
					   {"\x1b[F", action_end}, /* END */
					   {"\x1b[A", action_prev}, /* UP */
					   {"\x1bOA", action_prev}, /* UP */
					   {"\x1b[B", action_next}, /* DOWN */
					   {"\x1bOB", action_next}, /* DOWN */
					   {"\x1b[5~", action_pageup},
					   {"\x1b[6~", action_pagedown},
					   {"\x1b[200~", action_ignore},
					   {"\x1b[201~", action_ignore},
					   {NULL, NULL}};

#undef KEY_CTRL

static void handle_input(tty_interface_t *state, const char *s, int handle_ambiguous_key) {
	state->ambiguous_key_pending = 0;

	char *input = state->input;
	strcat(state->input, s);

	/* Figure out if we have completed a keybinding and whether we're in the
	 * middle of one (both can happen, because of Esc). */
	int found_keybinding = -1;
	int in_middle = 0;
	for (int i = 0; keybindings[i].key; i++) {
		if (!strcmp(input, keybindings[i].key))
			found_keybinding = i;
		else if (!strncmp(input, keybindings[i].key, strlen(state->input)))
			in_middle = 1;
	}

	/* If we have an unambiguous keybinding, run it.  */
	if (found_keybinding != -1 && (!in_middle || handle_ambiguous_key)) {
		keybindings[found_keybinding].action(state);
		strcpy(input, "");
		return;
	}

	/* We could have a complete keybinding, or could be in the middle of one.
	 * We'll need to wait a few milliseconds to find out. */
	if (found_keybinding != -1 && in_middle) {
		state->ambiguous_key_pending = 1;
		return;
	}

	/* Wait for more if we are in the middle of a keybinding */
	if (in_middle)
		return;

	/* No matching keybinding, add to search */
	for (int i = 0; input[i]; i++)
		if (isprint_unicode(input[i]))
			append_search(state, input[i]);

	/* We have processed the input, so clear it */
	strcpy(input, "");
}

int tty_interface_run(tty_interface_t *state) {
	draw(state);

	for (;;) {
		do {
			while(!tty_input_ready(state->tty, -1, 1)) {
				/* We received a signal (probably WINCH) */
				draw(state);
			}

			char s[2] = {tty_getchar(state->tty), '\0'};
			handle_input(state, s, 0);

			if (state->exit >= 0)
				return state->exit;

			/* Avoid a full UI redraw between bytes of a multi-byte key (e.g. arrow
			 * CSI sequences). draw() is expensive (borders, colors, clear-to-EOL per
			 * row); redrawing on partial input causes visible flicker and delay. */
			if (state->input[0] == '\0')
				draw(state);
		} while (tty_input_ready(state->tty, state->ambiguous_key_pending ? KEYTIMEOUT : 0, 0));

		if (state->ambiguous_key_pending) {
			char s[1] = "";
			handle_input(state, s, 1);

			if (state->exit >= 0)
				return state->exit;
		}

		update_state(state);
	}

	return state->exit;
}
