/*
 * YaOS graphical bootloader.
 *
 * Shows a small splash/manager/flash UI on the ST7796 panel.  If the user
 * does not touch the splash within a few seconds the active firmware slot is
 * started (default 0x00100000).  Touching the splash opens a file manager
 * that can flash any .bin image found in /boot and then jump to it.
 *
 * A small partition manager splits the 16 MB flash into firmware slots.  The
 * default layout reserves the first 1 MB for SBL/YaOS and creates three 4 MB
 * slots, leaving 3 MB free.  /boot/partitions.txt can override the layout and
 * /boot/active.txt remembers the active slot.
 *
 * The UI deliberately uses only the public LCD/touch/flash/FAT APIs so it
 * can live next to the serial shell without changing the drivers.
 */

#include <foundation.h>
#include <kernel/task.h>
#include <kernel/timer.h>
#include <kernel/mm.h>
#include <drivers/lcd.h>
#include <drivers/touch.h>
#include <drivers/flash.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>

#include "fat_filelib.h"
#include "../shell/fsutil.h"
#include "../../drivers/lcd/font8x16.h"

/* Palette taken from the HTML mock-up. */
#define UI_BG_TOP	RGB565(22, 50, 74)
#define UI_BG		RGB565(7, 16, 24)
#define UI_PANEL	RGB565(15, 29, 42)
#define UI_PANEL2	RGB565(19, 38, 54)
#define UI_LINE		RGB565(35, 64, 85)
#define UI_TEXT		RGB565(232, 243, 255)
#define UI_MUTED	RGB565(143, 168, 191)
#define UI_ACCENT	RGB565(69, 217, 163)
#define UI_ACCENT2	RGB565(77, 163, 255)
#define UI_WARN		RGB565(255, 204, 102)
#define UI_DANGER	RGB565(255, 107, 122)
#define UI_DARK		RGB565(5, 32, 22)
#define UI_SEL		RGB565(16, 40, 34)
#define UI_TRACK	RGB565(8, 19, 29)
#define UI_WARNBG	RGB565(40, 32, 16)
#define UI_DANGERBG	RGB565(44, 18, 24)

#define UI_FW_OFFSET	0x00100000u

#define UI_MAX_FILES	16
#define UI_VISIBLE	4
#define UI_ROW_X	11
#define UI_ROW_Y	126
#define UI_ROW_W	298
#define UI_ROW_H	42

#define UI_PART_START	0x00100000u
#define UI_PART_MIN	0x00100000u	/* 1 MB minimum per slot */
#define UI_PART_DEFAULT	0x00400000u	/* suggested new slot size */
#define UI_PART_STEP	0x00100000u	/* 1 MB editor step */
#define UI_MAX_PARTS	16
#define UI_PART_VISIBLE	3

/*
 * 4 KB backup of the partition table at the end of the reserved 1 MB
 * (SBL starts at 0x2000, YaOS at 0x5000 and the first slot at 0x100000).
 * The FAT file /boot/partitions.txt is the editable copy; this sector is
 * the reliable copy if the card is removed or a FAT write fails.
 */
#define UI_PART_CFG_ADDR	0x000FF000u
#define UI_PART_CFG_MAGIC	0x31545059u	/* "YPT1" */

#define UI_PART_ROW_Y	158
#define UI_PART_ROW_H	44
#define UI_PART_FREE_Y	292

#define UI_ACT_BACK	0
#define UI_ACT_FLASH	1
#define UI_ACT_BOOT	2
#define UI_ACT_PARTS	3

enum ui_stage {
	UI_ST_OPEN = 0,
	UI_ST_ERASE,
	UI_ST_WRITE,
	UI_ST_VERIFY,
	UI_ST_DONE
};

struct ui_file {
	char name[64];
	uint32_t size;
};

struct ui_part {
	char name[16];
	uint32_t offset;
	uint32_t size;
};

struct ui_parts_hdr {
	uint32_t magic;
	uint32_t version;
	uint32_t count;
	uint32_t active;
	uint32_t crc;
	uint32_t reserved[3];
};

static struct ui_file ui_files[UI_MAX_FILES];
static int ui_file_count;
static int ui_sel;
static int ui_first;
static enum ui_stage ui_last_stage;

static struct ui_part ui_parts[UI_MAX_PARTS];
static int ui_part_count;
static int ui_part_sel;
static int ui_part_top;
static int ui_active_part;
static bool ui_parts_custom;
static int ui_parts_source;	/* 0 default, 1 FAT file, 2 flash backup */
static bool ui_creating;
static uint32_t ui_new_size;
static int ui_confirm;		/* 0 none, 1 delete, 2 merge, 3 hint */

/* ------------------------------------------------------------------ *
 * Small drawing helpers
 * ------------------------------------------------------------------ */

static int abs_i(int v)
{
	return (v < 0) ? -v : v;
}

static int isqrt_i(int v)
{
	int r = 0;

	while ((r + 1) * (r + 1) <= v)
		r++;
	return r;
}

static uint16_t blend565(uint16_t a, uint16_t b, int t)
{
	int ar = (a >> 11) & 0x1F;
	int ag = (a >> 5) & 0x3F;
	int ab = a & 0x1F;
	int br = (b >> 11) & 0x1F;
	int bg = (b >> 5) & 0x3F;
	int bb = b & 0x1F;
	int r = ar + (br - ar) * t / 255;
	int g = ag + (bg - ag) * t / 255;
	int bl = ab + (bb - ab) * t / 255;

	return (uint16_t)((r << 11) | (g << 5) | bl);
}

static void fill_round(int x, int y, int w, int h, int r, uint16_t color)
{
	int i, dx, dy;

	if (w <= 0 || h <= 0)
		return;

	if (r < 0)
		r = 0;
	if (r * 2 > w)
		r = w / 2;
	if (r * 2 > h)
		r = h / 2;
	if (r == 0) {
		lcd_fill_rect(x, y, w, h, color);
		return;
	}

	lcd_fill_rect(x + r, y, w - 2 * r, h, color);
	lcd_fill_rect(x, y + r, r, h - 2 * r, color);
	lcd_fill_rect(x + w - r, y + r, r, h - 2 * r, color);

	for (i = 0; i < r; i++) {
		dy = r - i - 1;
		dx = r - isqrt_i(r * r - dy * dy);
		lcd_fill_rect(x + dx, y + i, w - 2 * dx, 1, color);
		lcd_fill_rect(x + dx, y + h - 1 - i, w - 2 * dx, 1, color);
	}
}

static void fill_diamond(int cx, int cy, int r, uint16_t color)
{
	int dy, w;

	for (dy = -r; dy <= r; dy++) {
		w = r - abs_i(dy);
		if (w > 0)
			lcd_fill_rect(cx - w, cy + dy, 2 * w, 1, color);
	}
}

static void text_clip(const char *s, int x, int y, int max_chars,
		      uint16_t fg, uint16_t bg)
{
	char buf[64];
	int n = 0;

	if (max_chars > (int)sizeof(buf) - 1)
		max_chars = (int)sizeof(buf) - 1;

	if (s != NULL) {
		while (s[n] != '\0' && n < max_chars) {
			buf[n] = s[n];
			n++;
		}
	}
	buf[n] = '\0';
	lcd_text(buf, x, y, fg, bg);
}

static void text_right(const char *s, int right, int y, int max_chars,
		       uint16_t fg, uint16_t bg)
{
	char buf[64];
	int n = 0;

	if (max_chars > (int)sizeof(buf) - 1)
		max_chars = (int)sizeof(buf) - 1;

	if (s != NULL) {
		while (s[n] != '\0' && n < max_chars) {
			buf[n] = s[n];
			n++;
		}
	}
	buf[n] = '\0';
	lcd_text(buf, right - n * 8, y, fg, bg);
}

static void text_center(const char *s, int y, uint16_t fg, uint16_t bg)
{
	int n = (s != NULL) ? (int)strlen(s) : 0;
	int x = (LCD_W - n * 8) / 2;

	if (x < 0) {
		text_clip(s, 0, y, LCD_W / 8, fg, bg);
		return;
	}
	lcd_text((s != NULL) ? s : "", x, y, fg, bg);
}

static void text_center_in(const char *s, int x, int y, int w, int h,
			   uint16_t fg, uint16_t bg)
{
	int n = (s != NULL) ? (int)strlen(s) : 0;

	if (n * 8 > w) {
		text_clip(s, x + 4, y + (h - LCD_TEXT_H) / 2, (w - 8) / 8,
			  fg, bg);
		return;
	}
	lcd_text((s != NULL) ? s : "", x + (w - n * 8) / 2,
		 y + (h - LCD_TEXT_H) / 2, fg, bg);
}

/*
 * Draw a string with an integer scale factor.  The LCD driver only exposes
 * an 8x16 font, so the glyph is expanded into a small RGB565 cell and sent
 * with lcd_blit().  Scale is clamped to 4 to keep the stack buffer bounded.
 */
static void text_scale_clip(const char *s, int x, int y, int scale,
			    int max_chars, uint16_t fg, uint16_t bg)
{
	uint16_t cell[FONT_W * FONT_H * 4 * 4];
	int cw, ch, n, row, col, sx, sy;

	if (s == NULL)
		return;
	if (scale < 1)
		scale = 1;
	if (scale > 4)
		scale = 4;

	cw = FONT_W * scale;
	ch = FONT_H * scale;
	n = 0;
	while (s[n] != '\0' && n < max_chars && x + cw <= LCD_W) {
		unsigned chch = (unsigned char)s[n++];

		if (chch < 32 || chch > 126)
			chch = '?';

		for (row = 0; row < FONT_H; row++) {
			uint8_t bits = font8x16[chch - 32][row];

			for (col = 0; col < FONT_W; col++) {
				uint16_t c = (bits & (0x80u >> col)) ? fg : bg;

				for (sy = 0; sy < scale; sy++) {
					for (sx = 0; sx < scale; sx++) {
						cell[(row * scale + sy) * cw +
						     col * scale + sx] = c;
					}
				}
			}
		}
		lcd_blit(x, y, cw, ch, cell);
		x += cw;
	}
}

static void text_scale_center(const char *s, int y, int scale,
			      uint16_t fg, uint16_t bg)
{
	int n = (s != NULL) ? (int)strlen(s) : 0;
	int w = n * 8 * scale;
	int x = (LCD_W - w) / 2;

	if (x < 0) {
		text_scale_clip(s, 0, y, scale, LCD_W / (8 * scale), fg, bg);
		return;
	}
	text_scale_clip(s, x, y, scale, n, fg, bg);
}

static void format_size(uint32_t size, char *buf, size_t n)
{
	if (size >= 1024u * 1024u) {
		uint32_t mb = size / (1024u * 1024u);
		uint32_t frac = (size % (1024u * 1024u)) * 100u /
				(1024u * 1024u);

		snprintf(buf, n, "%u.%02u MB", (unsigned)mb, (unsigned)frac);
	} else if (size >= 1024u) {
		snprintf(buf, n, "%u KB", (unsigned)(size / 1024u));
	} else {
		snprintf(buf, n, "%u B", (unsigned)size);
	}
}

static void draw_bg(void)
{
	lcd_fill(UI_BG);
}

static void draw_splash_bg(void)
{
	int i;

	for (i = 0; i < 4; i++) {
		uint16_t c = blend565(UI_BG_TOP, UI_BG, i * 255 / 3);

		lcd_fill_rect(0, i * 30, LCD_W, 30, c);
	}
	lcd_fill_rect(0, 120, LCD_W, LCD_H - 120, UI_BG);
}

static void draw_header(const char *r1, const char *r2, uint16_t rc)
{
	lcd_fill_rect(0, 0, LCD_W, 42, UI_PANEL);
	lcd_text("YAOS", 12, 13, UI_ACCENT, UI_PANEL);
	lcd_text(" Bootloader", 44, 13, UI_TEXT, UI_PANEL);
	if (r1 != NULL)
		text_right(r1, LCD_W - 12, 6, 18, UI_MUTED, UI_PANEL);
	if (r2 != NULL)
		text_right(r2, LCD_W - 12, 22, 18, rc, UI_PANEL);
	lcd_fill_rect(0, 42, LCD_W, 1, UI_LINE);
}

static void draw_button(int x, int y, int w, int h, const char *label,
			bool primary, bool enabled)
{
	uint16_t bg, fg;

	if (primary) {
		bg = enabled ? UI_ACCENT : UI_PANEL2;
		fg = enabled ? UI_DARK : UI_MUTED;
		fill_round(x, y, w, h, 10, bg);
	} else {
		bg = UI_PANEL2;
		fg = enabled ? UI_TEXT : UI_MUTED;
		fill_round(x, y, w, h, 10, UI_LINE);
		fill_round(x + 1, y + 1, w - 2, h - 2, 9, bg);
	}
	text_center_in(label, x, y, w, h, fg, bg);
}

static void draw_file_icon(int x, int y, uint16_t color, uint16_t bg)
{
	lcd_fill_rect(x, y, 14, 18, color);
	lcd_fill_rect(x + 2, y + 2, 10, 14, bg);
	lcd_fill_rect(x + 4, y + 6, 6, 1, color);
	lcd_fill_rect(x + 4, y + 9, 6, 1, color);
	lcd_fill_rect(x + 4, y + 12, 4, 1, color);
}

static void draw_scroll_arrow(int x, int y, bool up, bool enabled)
{
	uint16_t bg = enabled ? UI_PANEL2 : UI_PANEL;
	uint16_t fg = enabled ? UI_ACCENT : UI_MUTED;

	fill_round(x, y, 18, 18, 5, UI_LINE);
	fill_round(x + 1, y + 1, 16, 16, 4, bg);
	text_center_in(up ? "^" : "v", x, y, 18, 18, fg, bg);
}

static void draw_small_button(int x, int y, const char *label, bool enabled)
{
	uint16_t bg = enabled ? UI_PANEL2 : UI_PANEL;
	uint16_t fg = enabled ? UI_TEXT : UI_MUTED;

	fill_round(x, y, 18, 18, 5, UI_LINE);
	fill_round(x + 1, y + 1, 16, 16, 4, bg);
	text_center_in(label, x, y, 18, 18, fg, bg);
}

/* ------------------------------------------------------------------ *
 * Touch helpers
 * ------------------------------------------------------------------ */

static bool read_touch(int *x, int *y)
{
	touch_point_t pts[TOUCH_MAX_POINTS];
	int n = touch_read(pts, TOUCH_MAX_POINTS);

	if (n > 0) {
		*x = (int)pts[0].x;
		*y = (int)pts[0].y;
		return true;
	}
	return false;
}

static void wait_release(void)
{
	touch_point_t pts[TOUCH_MAX_POINTS];
	int i;

	for (i = 0; i < 250; i++) {
		if (touch_read(pts, TOUCH_MAX_POINTS) <= 0)
			break;
		msleep(20);
	}
	msleep(120);
}

static bool wait_tap(int *x, int *y)
{
	for (;;) {
		if (read_touch(x, y)) {
			wait_release();
			printf("bootui: tap %d,%d\n", *x, *y);
			return true;
		}
		msleep(20);
	}
}

/* ------------------------------------------------------------------ *
 * FAT file list
 * ------------------------------------------------------------------ */

static bool ends_with_bin(const char *name)
{
	size_t len = strlen(name);

	return len >= 4 && strcmp(name + len - 4, ".bin") == 0;
}

static void load_files(void)
{
	FL_DIR dir;
	fl_dirent ent;
	int i;

	ui_file_count = 0;
	ui_sel = 0;
	ui_first = 0;

	if (!fs_mounted())
		return;
	if (fl_opendir("/boot", &dir) == NULL)
		return;

	while (ui_file_count < UI_MAX_FILES &&
	       fl_readdir(&dir, &ent) == 0) {
		size_t len, copy;

		if (ent.is_dir || !ends_with_bin(ent.filename))
			continue;

		len = strlen(ent.filename);
		copy = len < sizeof(ui_files[0].name) - 1 ?
		       len : sizeof(ui_files[0].name) - 1;
		memcpy(ui_files[ui_file_count].name, ent.filename, copy);
		ui_files[ui_file_count].name[copy] = '\0';
		ui_files[ui_file_count].size = (uint32_t)ent.size;
		ui_file_count++;
	}
	fl_closedir(&dir);

	for (i = 0; i < ui_file_count; i++) {
		if (strcmp(ui_files[i].name, "xinu.bin") == 0) {
			ui_sel = i;
			break;
		}
	}
	if (ui_file_count > 0 && ui_files[ui_sel].size == 0) {
		for (i = 0; i < ui_file_count; i++) {
			if (ui_files[i].size != 0) {
				ui_sel = i;
				break;
			}
		}
	}
	if (ui_sel < ui_first)
		ui_first = ui_sel;
	if (ui_sel >= ui_first + UI_VISIBLE)
		ui_first = ui_sel - UI_VISIBLE + 1;
	if (ui_first < 0)
		ui_first = 0;
	if (ui_file_count <= UI_VISIBLE)
		ui_first = 0;
	else if (ui_first > ui_file_count - UI_VISIBLE)
		ui_first = ui_file_count - UI_VISIBLE;
}

static void scroll_files(int delta)
{
	int max_first;
	int nf;

	max_first = (ui_file_count > UI_VISIBLE) ?
		    ui_file_count - UI_VISIBLE : 0;
	nf = ui_first + delta;
	if (nf < 0)
		nf = 0;
	if (nf > max_first)
		nf = max_first;
	if (nf == ui_first)
		return;

	ui_first = nf;
	if (ui_sel < ui_first)
		ui_sel = ui_first;
	if (ui_sel >= ui_first + UI_VISIBLE)
		ui_sel = ui_first + UI_VISIBLE - 1;
	if (ui_sel >= ui_file_count)
		ui_sel = ui_file_count - 1;
}

/* ------------------------------------------------------------------ *
 * Partition table
 *
 * The bootloader lives in the first 1 MB.  The remaining 15 MB is divided
 * into three 4 MB firmware slots by default, leaving 3 MB unallocated.  The
 * layout can be overridden with /boot/partitions.txt:
 *
 *     name;offset;size
 *     SLOT A;0x00100000;0x00400000
 *     ...
 *
 * The selected boot slot is stored in /boot/active.txt.
 * ------------------------------------------------------------------ */

static bool parse_u32(const char *s, uint32_t *out)
{
	char *end;
	long v;

	if (s == NULL)
		return false;
	while (*s == ' ' || *s == '\t')
		s++;
	v = strtol(s, &end, 0);
	if (end == s)
		return false;
	while (*end == ' ' || *end == '\t' || *end == '\r')
		end++;
	if (*end != '\0' || v < 0)
		return false;

	*out = (uint32_t)v;
	return true;
}

static void parts_default(void)
{
	ui_part_count = 3;
	ui_part_sel = 0;

	strcpy(ui_parts[0].name, "SLOT A");
	ui_parts[0].offset = UI_PART_START;
	ui_parts[0].size = UI_PART_DEFAULT;

	strcpy(ui_parts[1].name, "SLOT B");
	ui_parts[1].offset = UI_PART_START + UI_PART_DEFAULT;
	ui_parts[1].size = UI_PART_DEFAULT;

	strcpy(ui_parts[2].name, "SLOT C");
	ui_parts[2].offset = UI_PART_START + 2u * UI_PART_DEFAULT;
	ui_parts[2].size = UI_PART_DEFAULT;

	ui_parts_custom = false;
}

static void parts_sort(void)
{
	int i, j;

	for (i = 1; i < ui_part_count; i++) {
		struct ui_part key = ui_parts[i];

		j = i - 1;
		while (j >= 0 && ui_parts[j].offset > key.offset) {
			ui_parts[j + 1] = ui_parts[j];
			j--;
		}
		ui_parts[j + 1] = key;
	}
}

static bool parts_valid(const struct ui_part *p, int n)
{
	int i, j;

	if (n <= 0 || n > UI_MAX_PARTS)
		return false;

	for (i = 0; i < n; i++) {
		if (p[i].offset < UI_PART_START ||
		    p[i].size < UI_PART_MIN)
			return false;
		if (p[i].offset > FLASH_SIZE ||
		    p[i].size > FLASH_SIZE - p[i].offset)
			return false;
		for (j = 0; j < i; j++) {
			if (p[i].offset < p[j].offset + p[j].size &&
			    p[j].offset < p[i].offset + p[i].size)
				return false;
		}
	}
	return true;
}

static void save_parts_flash(void)
{
	struct ui_parts_hdr hdr;
	struct ui_parts_hdr check;
	uint32_t len;
	uint32_t crc;

	len = (uint32_t)ui_part_count * sizeof(struct ui_part);
	crc = flashCrc32Buffer(ui_parts, len);

	memset(&hdr, 0, sizeof(hdr));
	hdr.magic = UI_PART_CFG_MAGIC;
	hdr.version = 1;
	hdr.count = (uint32_t)ui_part_count;
	hdr.active = (uint32_t)ui_active_part;
	hdr.crc = crc;

	if (flashErase(UI_PART_CFG_ADDR, FLASH_SECTOR_SIZE) != 0) {
		printf("bootui: cannot erase parts config\n");
		return;
	}
	if (flashWrite(UI_PART_CFG_ADDR, &hdr, sizeof(hdr)) != 0 ||
	    (len != 0 &&
	     flashWrite(UI_PART_CFG_ADDR + sizeof(hdr), ui_parts,
			len) != 0)) {
		printf("bootui: cannot write parts config\n");
		return;
	}
	if (flashRead(UI_PART_CFG_ADDR, &check, sizeof(check)) != 0 ||
	    check.magic != UI_PART_CFG_MAGIC || check.crc != crc ||
	    check.count != (uint32_t)ui_part_count) {
		printf("bootui: parts config verify failed\n");
		return;
	}

	printf("bootui: parts flash saved count=%d active=%d\n",
	       ui_part_count, ui_active_part);
}

static bool load_parts_flash(uint32_t *active)
{
	struct ui_parts_hdr hdr;
	struct ui_part tmp[UI_MAX_PARTS];
	uint32_t len;
	int i;

	if (flashRead(UI_PART_CFG_ADDR, &hdr, sizeof(hdr)) != 0)
		return false;
	if (hdr.magic != UI_PART_CFG_MAGIC || hdr.version != 1 ||
	    hdr.count == 0 || hdr.count > UI_MAX_PARTS)
		return false;

	len = hdr.count * sizeof(struct ui_part);
	if (flashRead(UI_PART_CFG_ADDR + sizeof(hdr), tmp, len) != 0)
		return false;
	if (flashCrc32Buffer(tmp, len) != hdr.crc)
		return false;
	if (!parts_valid(tmp, (int)hdr.count))
		return false;

	for (i = 0; i < (int)hdr.count; i++)
		ui_parts[i] = tmp[i];
	ui_part_count = (int)hdr.count;
	parts_sort();
	if (active != NULL)
		*active = (hdr.active < hdr.count) ? hdr.active : 0;
	return true;
}

static uint32_t part_gap_after(int i)
{
	uint32_t end;
	uint32_t next;

	if (i < 0 || i >= ui_part_count)
		return 0;
	end = ui_parts[i].offset + ui_parts[i].size;
	next = (i + 1 < ui_part_count) ? ui_parts[i + 1].offset : FLASH_SIZE;
	if (next <= end)
		return 0;
	return next - end;
}

static uint32_t parts_free(void)
{
	uint32_t used = 0;
	int i;

	for (i = 0; i < ui_part_count; i++)
		used += ui_parts[i].size;

	if (used >= FLASH_SIZE - UI_PART_START)
		return 0;
	return (FLASH_SIZE - UI_PART_START) - used;
}

static const struct ui_part *active_part(void)
{
	if (ui_active_part < 0 || ui_active_part >= ui_part_count)
		return NULL;
	return &ui_parts[ui_active_part];
}

static bool parse_part_line(char *line, struct ui_part *out,
			    const struct ui_part *existing, int n)
{
	char *s1, *s2, *name, *end, *cr;
	const char *nm;
	uint32_t off, sz;
	int i, len;

	cr = strchr(line, '\r');
	if (cr != NULL)
		*cr = '\0';
	while (*line == ' ' || *line == '\t')
		line++;
	if (*line == '\0' || *line == '#')
		return false;

	s1 = strchr(line, ';');
	if (s1 == NULL)
		return false;
	*s1 = '\0';
	s2 = strchr(s1 + 1, ';');
	if (s2 == NULL)
		return false;
	*s2 = '\0';

	if (!parse_u32(s1 + 1, &off) || !parse_u32(s2 + 1, &sz))
		return false;
	if (off < UI_PART_START || sz < UI_PART_MIN)
		return false;
	if (off > FLASH_SIZE || sz > FLASH_SIZE - off)
		return false;

	for (i = 0; i < n; i++) {
		if (off < existing[i].offset + existing[i].size &&
		    existing[i].offset < off + sz)
			return false;
	}

	name = line;
	end = s1;
	while (*name == ' ' || *name == '\t')
		name++;
	while (end > name && (end[-1] == ' ' || end[-1] == '\t'))
		end--;
	len = (int)(end - name);
	nm = name;
	if (len <= 0) {
		nm = "PART";
		len = 4;
	}
	if (len > (int)sizeof(out->name) - 1)
		len = (int)sizeof(out->name) - 1;
	memcpy(out->name, nm, len);
	out->name[len] = '\0';
	out->offset = off;
	out->size = sz;
	return true;
}

static void load_parts(void)
{
	struct ui_part tmp[UI_MAX_PARTS];
	char buf[1024];
	char *p;
	void *fp;
	uint32_t flash_active = 0;
	bool flash_ok, fat_ok = false;
	int n, count = 0, i;

	parts_default();
	ui_parts_source = 0;
	ui_active_part = 0;

	/*
	 * The flash sector is the reliable copy: it survives a missing or
	 * read-only card and is also what the UI writes when a FAT save fails.
	 */
	flash_ok = load_parts_flash(&flash_active);
	if (flash_ok) {
		ui_parts_source = 2;
		ui_parts_custom = true;
		ui_active_part = (int)flash_active;
	}

	if (!fs_mounted())
		goto done;

	fp = fl_fopen("/boot/partitions.txt", "r");
	if (fp == NULL)
		goto done;
	n = fl_fread(buf, 1, sizeof(buf) - 1, fp);
	fl_fclose(fp);
	if (n <= 0)
		goto done;
	buf[n] = '\0';

	p = buf;
	while (*p != '\0' && count < UI_MAX_PARTS) {
		char *next = strchr(p, '\n');

		if (next != NULL)
			*next = '\0';
		if (parse_part_line(p, &tmp[count], tmp, count))
			count++;
		if (next != NULL)
			p = next + 1;
		else
			break;
	}

	if (count == 0)
		goto done;

	/* The editable FAT file wins over the flash backup. */
	for (i = 0; i < count; i++)
		ui_parts[i] = tmp[i];
	ui_part_count = count;
	parts_sort();
	ui_part_sel = 0;
	ui_parts_custom = true;
	ui_parts_source = 1;
	fat_ok = true;

	if (flash_ok && flash_active < (uint32_t)count)
		ui_active_part = (int)flash_active;
	else
		ui_active_part = 0;

	/* Seed the flash backup from the FAT file on first boot. */
	if (!flash_ok)
		save_parts_flash();

done:
	if (ui_active_part < 0 || ui_active_part >= ui_part_count)
		ui_active_part = 0;
	printf("bootui: parts fat=%d flash=%d count=%d active=%d source=%d\n",
	       fat_ok ? 1 : 0, flash_ok ? 1 : 0, ui_part_count,
	       ui_active_part, ui_parts_source);
}

static void load_active(void)
{
	char buf[32];
	char *end;
	void *fp;
	int n;
	long v;

	/* Keep the active slot loaded from the flash backup if the card fails. */
	if (!fs_mounted())
		return;

	fp = fl_fopen("/boot/active.txt", "r");
	if (fp == NULL)
		return;
	n = fl_fread(buf, 1, sizeof(buf) - 1, fp);
	fl_fclose(fp);
	if (n <= 0)
		return;
	buf[n] = '\0';

	v = strtol(buf, &end, 10);
	if (end != buf && v >= 0 && v < ui_part_count) {
		ui_active_part = (int)v;
		printf("bootui: active from file %d\n", ui_active_part);
	}
}

static bool save_parts_file(const char *text, int len)
{
	char verify[1024];
	void *fp;
	int wrote, got;

	if (!fs_mounted())
		return false;

	fp = fl_fopen("/boot/partitions.txt", "w");
	if (fp == NULL)
		return false;
	wrote = fl_fwrite(text, 1, len, fp);
	fl_fclose(fp);
	if (wrote != len) {
		printf("bootui: partitions short write %d/%d\n", wrote, len);
		fl_remove("/boot/partitions.txt");
		return false;
	}

	/* Verify the file really reached the card before trusting it. */
	fp = fl_fopen("/boot/partitions.txt", "r");
	if (fp == NULL)
		return false;
	got = fl_fread(verify, 1, sizeof(verify), fp);
	fl_fclose(fp);
	if (got != len || memcmp(text, verify, len) != 0) {
		printf("bootui: partitions read-back %d/%d\n", got, len);
		fl_remove("/boot/partitions.txt");
		return false;
	}
	return true;
}

static void save_parts(void)
{
	char buf[1024];
	bool fat_ok;
	int i, n = 0, len;

	for (i = 0; i < ui_part_count; i++) {
		len = snprintf(buf + n, sizeof(buf) - n,
			       "%s;0x%08x;0x%08x\n",
			       ui_parts[i].name,
			       (unsigned)ui_parts[i].offset,
			       (unsigned)ui_parts[i].size);
		if (len <= 0 || n + len >= (int)sizeof(buf))
			break;
		n += len;
	}

	fat_ok = (n > 0) && save_parts_file(buf, n);
	if (fat_ok) {
		ui_parts_source = 1;
		printf("bootui: partitions saved (%d bytes)\n", n);
	} else {
		ui_parts_source = 2;
		printf("bootui: partitions FAT save failed; flash backup\n");
	}
	save_parts_flash();
}

static void save_active(void)
{
	char buf[16];
	void *fp;
	int n;

	if (fs_mounted()) {
		fp = fl_fopen("/boot/active.txt", "w");
		if (fp == NULL) {
			printf("bootui: cannot write active.txt\n");
		} else {
			n = snprintf(buf, sizeof(buf), "%d\n",
				     ui_active_part);
			if (n > 0)
				fl_fwrite(buf, 1, n, fp);
			fl_fclose(fp);
			printf("bootui: active partition %d\n",
			       ui_active_part);
		}
	}
	/* Keep the active index in the reliable flash copy too. */
	save_parts_flash();
}

static void part_size_adjust(int delta)
{
	struct ui_part *p;

	if (ui_part_sel < 0 || ui_part_sel >= ui_part_count)
		return;
	p = &ui_parts[ui_part_sel];

	if (delta > 0) {
		if (part_gap_after(ui_part_sel) < UI_PART_STEP)
			return;
		p->size += UI_PART_STEP;
	} else {
		if (p->size < UI_PART_MIN + UI_PART_STEP)
			return;
		p->size -= UI_PART_STEP;
	}

	ui_parts_custom = true;
	save_parts();
}

static bool part_can_create(void)
{
	uint32_t cursor = UI_PART_START;
	int i;

	if (ui_part_count >= UI_MAX_PARTS)
		return false;

	for (i = 0; i < ui_part_count; i++) {
		if (ui_parts[i].offset > cursor &&
		    ui_parts[i].offset - cursor >= UI_PART_MIN)
			return true;
		cursor = ui_parts[i].offset + ui_parts[i].size;
	}

	return (FLASH_SIZE - cursor >= UI_PART_MIN);
}

static uint32_t part_max_gap(void)
{
	uint32_t cursor = UI_PART_START;
	uint32_t best = 0;
	uint32_t gap;
	int i;

	for (i = 0; i < ui_part_count; i++) {
		if (ui_parts[i].offset > cursor) {
			gap = ui_parts[i].offset - cursor;
			if (gap > best)
				best = gap;
		}
		cursor = ui_parts[i].offset + ui_parts[i].size;
	}
	if (FLASH_SIZE > cursor) {
		gap = FLASH_SIZE - cursor;
		if (gap > best)
			best = gap;
	}
	return best;
}

static void part_ensure_visible(void)
{
	if (ui_part_count <= 0) {
		ui_part_top = 0;
		return;
	}
	if (ui_part_sel < 0)
		ui_part_sel = 0;
	if (ui_part_sel >= ui_part_count)
		ui_part_sel = ui_part_count - 1;
	if (ui_part_sel < ui_part_top)
		ui_part_top = ui_part_sel;
	if (ui_part_sel >= ui_part_top + UI_PART_VISIBLE)
		ui_part_top = ui_part_sel - UI_PART_VISIBLE + 1;
	if (ui_part_top < 0)
		ui_part_top = 0;
	if (ui_part_top > ui_part_count - UI_PART_VISIBLE)
		ui_part_top = ui_part_count > UI_PART_VISIBLE ?
			      ui_part_count - UI_PART_VISIBLE : 0;
}

static bool part_can_merge(void)
{
	if (ui_part_sel < 0 || ui_part_sel >= ui_part_count)
		return false;
	if (ui_part_sel + 1 < ui_part_count)
		return true;
	return (ui_parts[ui_part_sel].offset +
		ui_parts[ui_part_sel].size < FLASH_SIZE);
}

static void part_new_name(char *buf, size_t n)
{
	bool used[26];
	int i, c;

	for (i = 0; i < 26; i++)
		used[i] = false;

	for (i = 0; i < ui_part_count; i++) {
		const char *s = ui_parts[i].name;

		if (strncmp(s, "SLOT ", 5) == 0 &&
		    s[5] >= 'A' && s[5] <= 'Z')
			used[s[5] - 'A'] = true;
	}

	for (c = 0; c < 26; c++) {
		if (!used[c]) {
			snprintf(buf, n, "SLOT %c", 'A' + c);
			return;
		}
	}
	snprintf(buf, n, "PART %d", ui_part_count + 1);
}

static bool part_create(uint32_t size)
{
	struct ui_part np;
	uint32_t cursor = UI_PART_START;
	uint32_t start = 0;
	int i, pos = -1;

	if (ui_part_count >= UI_MAX_PARTS || size < UI_PART_MIN)
		return false;

	for (i = 0; i < ui_part_count; i++) {
		if (ui_parts[i].offset > cursor &&
		    ui_parts[i].offset - cursor >= size) {
			start = cursor;
			pos = i;
			break;
		}
		cursor = ui_parts[i].offset + ui_parts[i].size;
	}

	if (pos < 0) {
		if (FLASH_SIZE - cursor < size)
			return false;
		start = cursor;
		pos = ui_part_count;
	}

	part_new_name(np.name, sizeof(np.name));
	np.offset = start;
	np.size = size;

	for (i = ui_part_count; i > pos; i--)
		ui_parts[i] = ui_parts[i - 1];
	ui_parts[pos] = np;
	ui_part_count++;

	if (ui_active_part >= pos)
		ui_active_part++;
	ui_part_sel = pos;
	ui_parts_custom = true;
	save_parts();
	save_active();

	printf("bootui: created %s at 0x%06x size 0x%06x\n", np.name,
	       (unsigned)np.offset, (unsigned)np.size);
	return true;
}

static bool part_delete(void)
{
	int i;
	int idx = ui_part_sel;

	if (idx < 0 || idx >= ui_part_count || ui_part_count <= 1)
		return false;

	for (i = idx; i < ui_part_count - 1; i++)
		ui_parts[i] = ui_parts[i + 1];
	ui_part_count--;

	if (ui_active_part == idx) {
		if (ui_active_part >= ui_part_count)
			ui_active_part = ui_part_count - 1;
	} else if (ui_active_part > idx) {
		ui_active_part--;
	}
	if (ui_part_sel >= ui_part_count)
		ui_part_sel = ui_part_count - 1;

	ui_parts_custom = true;
	save_parts();
	save_active();

	printf("bootui: deleted partition %d\n", idx);
	return true;
}

static bool part_merge(void)
{
	int i;
	int idx = ui_part_sel;
	uint32_t end;

	if (idx < 0 || idx >= ui_part_count)
		return false;

	if (idx + 1 < ui_part_count) {
		uint32_t new_size = ui_parts[idx + 1].offset +
				    ui_parts[idx + 1].size -
				    ui_parts[idx].offset;

		for (i = idx + 1; i < ui_part_count - 1; i++)
			ui_parts[i] = ui_parts[i + 1];
		ui_parts[idx].size = new_size;
		ui_part_count--;

		if (ui_active_part == idx + 1)
			ui_active_part = idx;
		else if (ui_active_part > idx + 1)
			ui_active_part--;
	} else {
		end = ui_parts[idx].offset + ui_parts[idx].size;
		if (end >= FLASH_SIZE)
			return false;
		ui_parts[idx].size = FLASH_SIZE - ui_parts[idx].offset;
	}

	ui_parts_custom = true;
	save_parts();
	save_active();

	printf("bootui: merged partition %d\n", idx);
	return true;
}

/* ------------------------------------------------------------------ *
 * Splash screen
 * ------------------------------------------------------------------ */

static void draw_logo(void)
{
	fill_round(105, 44, 110, 110, 24, UI_ACCENT);
	fill_round(107, 46, 106, 106, 22, RGB565(10, 24, 36));

	fill_diamond(160, 99, 32, UI_ACCENT2);
	fill_diamond(160, 99, 26, RGB565(10, 24, 36));
	fill_diamond(160, 99, 14, UI_ACCENT);

	lcd_fill_rect(116, 55, 6, 6, UI_ACCENT);
	lcd_fill_rect(198, 55, 6, 6, UI_ACCENT);
	lcd_fill_rect(116, 137, 6, 6, UI_ACCENT);
	lcd_fill_rect(198, 137, 6, 6, UI_ACCENT);
}

static void boot_line(int y, const char *tag, uint16_t tc, const char *text)
{
	lcd_text(tag, 28, y, tc, UI_PANEL);
	text_clip(text, 28 + 5 * 8, y, 29, UI_TEXT, UI_PANEL);
}

static void draw_splash_info(void)
{
	const struct ui_part *p = active_part();
	bool touch_ok = touch_present();
	bool sd_ok = fs_mounted();
	char buf[64];

	fill_round(20, 272, 280, 96, 10, UI_LINE);
	fill_round(21, 273, 278, 94, 9, UI_PANEL);

	boot_line(280, "[OK]", UI_ACCENT, "CPU ESP32-P4");
	boot_line(297, "[OK]", UI_ACCENT, "LCD ST7796 320x480");
	boot_line(314, touch_ok ? "[OK]" : "[!!]",
		  touch_ok ? UI_ACCENT : UI_DANGER,
		  touch_ok ? "Touch FT6336" : "Touch no detectado");
	boot_line(331, sd_ok ? "[OK]" : "[!!]",
		  sd_ok ? UI_ACCENT : UI_DANGER,
		  sd_ok ? "SD montada" : "SD no montada");

	if (sd_ok && p != NULL) {
		snprintf(buf, sizeof(buf), "Arranque: %s", p->name);
		boot_line(348, "[OK]", UI_ACCENT, buf);
	} else if (sd_ok && ui_file_count > 0) {
		snprintf(buf, sizeof(buf), "%d imagen(es) en /boot",
			 ui_file_count);
		boot_line(348, "[OK]", UI_ACCENT, buf);
	} else {
		boot_line(348, "[..]", UI_WARN, "Flash 0x100000");
	}
}

static void draw_touch_hint(bool touch_ok)
{
	uint16_t border = touch_ok ? UI_ACCENT2 : UI_DANGER;
	uint16_t bg = touch_ok ? RGB565(15, 40, 60) : RGB565(40, 20, 26);

	fill_round(60, 380, 200, 28, 14, border);
	fill_round(61, 381, 198, 26, 13, bg);
	text_center_in(touch_ok ? "Toca para continuar" :
		       "Touch no detectado", 60, 380, 200, 28,
		       touch_ok ? UI_TEXT : UI_DANGER, bg);
}

static void draw_countdown(int sec)
{
	char buf[32];

	snprintf(buf, sizeof(buf), "Arranque auto en %d s", sec);
	fill_round(60, 414, 200, 22, 11, UI_LINE);
	fill_round(61, 415, 198, 20, 10, UI_PANEL);
	text_center_in(buf, 60, 414, 200, 22, UI_WARN, UI_PANEL);
}

static void draw_splash_static(void)
{
	draw_splash_bg();
	draw_logo();

	text_scale_clip("YA", 112, 166, 3, 2, UI_TEXT, UI_BG);
	text_scale_clip("OS", 160, 166, 3, 2, UI_ACCENT, UI_BG);
	text_center("boot", 218, UI_ACCENT2, UI_BG);
	text_center("ESP32-P4 BOOTLOADER", 238, UI_MUTED, UI_BG);

	draw_splash_info();
	draw_touch_hint(touch_present());
	text_center("YAOS Boot v1.0", 458, UI_MUTED, UI_BG);
}

static bool splash_screen(void)
{
	int sec, i, x, y;
	bool touched = false;

	load_files();
	/* Reload after the first FAT directory scan: this is the point where
	 * the card is definitely ready, so a partition table that was not
	 * readable during early boot is picked up now. */
	load_parts();
	load_active();
	draw_splash_static();
	printf("bootui: splash (5s)\n");

	for (sec = 5; sec > 0 && !touched; sec--) {
		draw_countdown(sec);
		for (i = 0; i < 50; i++) {
			if (read_touch(&x, &y)) {
				touched = true;
				wait_release();
				printf("bootui: splash tap %d,%d -> manager\n",
				       x, y);
				break;
			}
			msleep(20);
		}
	}

	if (!touched)
		printf("bootui: timeout -> firmware\n");
	return touched;
}

/* ------------------------------------------------------------------ *
 * Manager screen
 * ------------------------------------------------------------------ */

static void draw_manager(void)
{
	char buf[64];
	char offbuf[16];
	const struct ui_file *f;
	const struct ui_part *dest = active_part();
	const char *state;
	uint16_t statec;
	bool valid, fit;
	int i;

	draw_bg();
	if (dest != NULL)
		snprintf(buf, sizeof(buf), "%s 0x%06x", dest->name,
			 (unsigned)dest->offset);
	else
		strcpy(buf, "Sin particiones");
	draw_header("SD /boot", buf, dest != NULL ? UI_ACCENT2 : UI_DANGER);

	fill_round(10, 52, 300, 24, 6, UI_LINE);
	fill_round(11, 53, 298, 22, 5, UI_PANEL);
	lcd_text("Ruta: /boot", 18, 56, UI_MUTED, UI_PANEL);
	snprintf(buf, sizeof(buf), "%d archivo(s)", ui_file_count);
	text_right(buf, 302, 56, 14, UI_MUTED, UI_PANEL);

	lcd_text("Selecciona una imagen", 12, 82, UI_MUTED, UI_BG);
	if (ui_file_count == 0) {
		snprintf(buf, sizeof(buf), "0 / 0");
	} else {
		int last = ui_first + UI_VISIBLE;

		if (last > ui_file_count)
			last = ui_file_count;
		snprintf(buf, sizeof(buf), "%d-%d / %d", ui_first + 1,
			 last, ui_file_count);
	}
	text_right(buf, 308, 82, 14, UI_MUTED, UI_BG);

	fill_round(10, 102, 300, 196, 8, UI_LINE);
	fill_round(11, 103, 298, 194, 7, UI_PANEL);
	lcd_fill_rect(11, 103, 298, 23, UI_PANEL2);
	lcd_text("ARCHIVO", 18, 108, UI_MUTED, UI_PANEL2);
	text_right("TAMANO", 286, 108, 8, UI_MUTED, UI_PANEL2);
	lcd_fill_rect(11, 126, 298, 1, UI_LINE);

	for (i = 0; i < UI_VISIBLE; i++) {
		int y = UI_ROW_Y + i * UI_ROW_H;
		int idx = ui_first + i;
		bool selected = (idx < ui_file_count && idx == ui_sel);
		uint16_t rowbg = selected ? UI_SEL : UI_PANEL;
		uint16_t namefg = selected ? UI_ACCENT : UI_TEXT;
		const char *name = "-";
		uint32_t size = 0;
		bool empty = true;

		if (idx < ui_file_count) {
			name = ui_files[idx].name;
			size = ui_files[idx].size;
			empty = (size == 0);
		}

		if (selected) {
			lcd_fill_rect(UI_ROW_X, y, UI_ROW_W, UI_ROW_H, UI_SEL);
			lcd_fill_rect(UI_ROW_X, y, 3, UI_ROW_H, UI_ACCENT);
		}

		draw_file_icon(18, y + 9,
			       selected ? UI_ACCENT : UI_ACCENT2, rowbg);
		text_clip(name, 50, y + 4, 22, namefg, rowbg);

		if (idx < ui_file_count) {
			text_clip(empty ? "Vacia" : "Imagen .bin",
				  50, y + 20, 22,
				  empty ? UI_DANGER : UI_MUTED, rowbg);
			format_size(size, buf, sizeof(buf));
			text_right(buf, 286, y + 12, 9,
				   selected ? UI_TEXT : UI_MUTED, rowbg);
		} else {
			text_right("", 286, y + 12, 9, UI_MUTED, rowbg);
		}
		lcd_fill_rect(UI_ROW_X, y + UI_ROW_H - 1, UI_ROW_W, 1,
			      UI_LINE);
	}

	draw_scroll_arrow(290, 103, true, ui_first > 0);
	draw_scroll_arrow(290, 277, false,
			  ui_first + UI_VISIBLE < ui_file_count);

	f = (ui_sel >= 0 && ui_sel < ui_file_count) ?
	    &ui_files[ui_sel] : NULL;
	valid = (f != NULL && f->size > 0);
	fit = (valid && dest != NULL && f->size <= dest->size);

	if (f == NULL) {
		state = "Sin SD";
		statec = UI_DANGER;
	} else if (!valid) {
		state = "Vacia";
		statec = UI_DANGER;
	} else if (dest == NULL) {
		state = "Sin part.";
		statec = UI_DANGER;
	} else if (!fit) {
		state = "No cabe";
		statec = UI_DANGER;
	} else {
		state = "Listo";
		statec = UI_ACCENT;
	}

	fill_round(10, 306, 300, 90, 8, UI_LINE);
	fill_round(11, 307, 298, 88, 7, UI_PANEL);
	text_clip(f != NULL ? f->name : "Sin imagenes", 18, 312, 34,
		  f != NULL ? UI_ACCENT : UI_MUTED, UI_PANEL);

	lcd_text("Tamano:", 18, 332, UI_MUTED, UI_PANEL);
	format_size(f != NULL ? f->size : 0, buf, sizeof(buf));
	text_clip(f != NULL ? buf : "-", 90, 332, 12, UI_TEXT, UI_PANEL);

	lcd_text("Destino:", 18, 350, UI_MUTED, UI_PANEL);
	text_clip(dest != NULL ? dest->name : "-", 90, 350, 9,
		  dest != NULL ? UI_TEXT : UI_MUTED, UI_PANEL);

	lcd_text("Origen:", 18, 368, UI_MUTED, UI_PANEL);
	text_clip("/boot", 90, 368, 12, UI_TEXT, UI_PANEL);

	lcd_text("Estado:", 170, 332, UI_MUTED, UI_PANEL);
	text_clip(state, 230, 332, 9, statec, UI_PANEL);

	lcd_text("CRC:", 170, 350, UI_MUTED, UI_PANEL);
	text_clip(f != NULL ? "Si" : "No", 230, 350, 9,
		  f != NULL ? UI_ACCENT : UI_MUTED, UI_PANEL);

	lcd_text("Flash:", 170, 368, UI_MUTED, UI_PANEL);
	if (dest != NULL) {
		snprintf(offbuf, sizeof(offbuf), "0x%06x",
			 (unsigned)dest->offset);
		text_clip(offbuf, 230, 368, 9, UI_TEXT, UI_PANEL);
	} else {
		text_clip("-", 230, 368, 9, UI_MUTED, UI_PANEL);
	}

	draw_button(10, 406, 88, 42, "Volver", false, true);
	draw_button(104, 406, 104, 42, "Particiones", false, true);
	draw_button(214, 406, 96, 42, "Flashear", true, fit);

	if (f == NULL)
		text_center("No hay imagenes .bin en /boot", 456,
			    UI_DANGER, UI_BG);
	else if (!valid)
		text_center("Imagen vacia: selecciona otra", 456,
			    UI_DANGER, UI_BG);
	else if (dest == NULL)
		text_center("No hay particiones disponibles", 456,
			    UI_DANGER, UI_BG);
	else if (!fit)
		text_center("La imagen no cabe en la particion", 456,
			    UI_DANGER, UI_BG);
	else
		text_center("Toca un archivo para seleccionarlo", 456,
			    UI_MUTED, UI_BG);
}

static int manager_screen(void)
{
	const struct ui_part *dest = active_part();
	int x, y;

	draw_manager();
	for (;;) {
		if (!wait_tap(&x, &y))
			continue;

		if (x >= 10 && x < 98 && y >= 406 && y < 448)
			return UI_ACT_BACK;

		if (x >= 104 && x < 208 && y >= 406 && y < 448)
			return UI_ACT_PARTS;

		if (x >= 214 && x < 310 && y >= 406 && y < 448) {
			if (ui_file_count > 0 &&
			    ui_sel >= 0 && ui_sel < ui_file_count &&
			    ui_files[ui_sel].size > 0 &&
			    dest != NULL &&
			    ui_files[ui_sel].size <= dest->size)
				return UI_ACT_FLASH;
			continue;
		}

		if (x >= 286 && x < 310 && y >= 101 && y < 123) {
			scroll_files(-1);
			draw_manager();
			continue;
		}

		if (x >= 286 && x < 310 && y >= 275 && y < 297) {
			scroll_files(1);
			draw_manager();
			continue;
		}

		if (y >= UI_ROW_Y &&
		    y < UI_ROW_Y + UI_VISIBLE * UI_ROW_H) {
			int row = (y - UI_ROW_Y) / UI_ROW_H;
			int idx = ui_first + row;

			if (row >= 0 && row < UI_VISIBLE &&
			    idx >= 0 && idx < ui_file_count) {
				ui_sel = idx;
				draw_manager();
			}
		}
	}
}

/* ------------------------------------------------------------------ *
 * Partition manager
 * ------------------------------------------------------------------ */

static int part_map_x(uint32_t off)
{
	uint32_t scale = FLASH_SIZE / 256u;

	return 11 + (int)(((off / 256u) * 298u) / scale);
}

static void draw_partition_map(void)
{
	uint32_t cursor = UI_PART_START;
	int i;

	fill_round(10, 92, 300, 36, 6, UI_LINE);
	fill_round(11, 93, 298, 34, 5, UI_PANEL);

	/* Reserved SBL + YaOS region (0 .. 1 MB). */
	{
		int rx = part_map_x(UI_PART_START);
		int rw = rx - 11;

		if (rw > 0) {
			lcd_fill_rect(11, 93, rw, 34, UI_LINE);
			text_center_in("B", 11, 93, rw, 34,
				       UI_MUTED, UI_LINE);
		}
	}

	for (i = 0; i < ui_part_count; i++) {
		int sx, sw;
		uint16_t bg, fg;

		if (ui_parts[i].offset > cursor) {
			int fx = part_map_x(cursor);
			int fw = part_map_x(ui_parts[i].offset) - fx;

			if (fw > 0) {
				lcd_fill_rect(fx, 93, fw, 34, UI_PANEL2);
				if (fw >= 40)
					text_center_in("LIBRE", fx, 93, fw, 34,
						       UI_MUTED, UI_PANEL2);
			}
		}

		sx = part_map_x(ui_parts[i].offset);
		sw = part_map_x(ui_parts[i].offset + ui_parts[i].size) - sx;
		if (i == ui_active_part) {
			bg = UI_ACCENT;
			fg = UI_DARK;
		} else if (i == ui_part_sel) {
			bg = UI_ACCENT2;
			fg = UI_DARK;
		} else {
			bg = RGB565(23, 56, 77);
			fg = UI_TEXT;
		}
		if (sw > 0) {
			lcd_fill_rect(sx, 93, sw, 34, bg);
			lcd_fill_rect(sx, 93, 1, 34, UI_LINE);
			if (sw >= 48)
				text_center_in(ui_parts[i].name, sx, 93, sw,
					       34, fg, bg);
		}
		cursor = ui_parts[i].offset + ui_parts[i].size;
	}

	if (cursor < FLASH_SIZE) {
		int fx = part_map_x(cursor);
		int fw = part_map_x(FLASH_SIZE) - fx;

		if (fw > 0) {
			lcd_fill_rect(fx, 93, fw, 34, UI_PANEL2);
			if (fw >= 40)
				text_center_in("LIBRE", fx, 93, fw, 34,
					       UI_MUTED, UI_PANEL2);
		}
	}
}

static void draw_partition_legend(void)
{
	char buf[32];
	char line[48];
	uint32_t free_space = parts_free();

	lcd_text("Reservado 1 MB", 12, 132, UI_MUTED, UI_BG);
	lcd_text("Slots", 140, 132, UI_MUTED, UI_BG);
	format_size(free_space, buf, sizeof(buf));
	snprintf(line, sizeof(line), "Libre %s", buf);
	text_right(line, 308, 132, 15, UI_MUTED, UI_BG);
}

static void draw_partition_rows(void)
{
	char buf[32];
	int i, j;

	part_ensure_visible();

	for (j = 0; j < UI_PART_VISIBLE; j++) {
		int y = UI_PART_ROW_Y + j * UI_PART_ROW_H;
		bool selected;
		bool active;
		uint16_t rowbg;
		uint16_t namefg;

		i = ui_part_top + j;
		if (i >= ui_part_count)
			break;

		selected = (i == ui_part_sel);
		active = (i == ui_active_part);
		rowbg = selected ? UI_SEL : UI_PANEL;
		namefg = active ? UI_ACCENT :
			  (selected ? UI_ACCENT2 : UI_TEXT);

		if (selected) {
			fill_round(10, y, 290, 40, 8, UI_SEL);
			lcd_fill_rect(10, y, 3, 40, UI_ACCENT);
		} else {
			fill_round(10, y, 290, 40, 8, UI_LINE);
			fill_round(11, y + 1, 288, 38, 7, UI_PANEL);
		}

		text_clip(ui_parts[i].name, 20, y + 4, 13, namefg, rowbg);
		snprintf(buf, sizeof(buf), "Inicio 0x%06x",
			 (unsigned)ui_parts[i].offset);
		text_clip(buf, 20, y + 22, 16, UI_MUTED, rowbg);

		format_size(ui_parts[i].size, buf, sizeof(buf));
		text_clip(buf, 130, y + 4, 9, UI_TEXT, rowbg);
		snprintf(buf, sizeof(buf), "Fin 0x%06x",
			 (unsigned)(ui_parts[i].offset + ui_parts[i].size));
		text_clip(buf, 150, y + 22, 14, UI_MUTED, rowbg);

		text_clip(active ? "Activo" : "Libre", 204, y + 4, 6,
			  active ? UI_ACCENT : UI_MUTED, rowbg);

		if (selected && !ui_creating) {
			draw_small_button(258, y + 11, "-",
					  ui_parts[i].size > UI_PART_MIN);
			draw_small_button(278, y + 11, "+",
					  part_gap_after(i) >= UI_PART_STEP);
		}
	}

	draw_scroll_arrow(302, UI_PART_ROW_Y, true, ui_part_sel > 0);
	draw_scroll_arrow(302, UI_PART_ROW_Y + 2 * UI_PART_ROW_H, false,
			  ui_part_sel + 1 < ui_part_count);
}

static void draw_partition_free(void)
{
	char buf[32];
	uint32_t free_space = parts_free();

	fill_round(10, UI_PART_FREE_Y, 300, 24, 6, UI_PANEL2);

	if (ui_creating) {
		lcd_text("NUEVO", 18, UI_PART_FREE_Y + 4,
			 UI_ACCENT2, UI_PANEL2);
		format_size(ui_new_size, buf, sizeof(buf));
		lcd_text(buf, 130, UI_PART_FREE_Y + 4, UI_TEXT, UI_PANEL2);
		draw_small_button(266, UI_PART_FREE_Y + 3, "-",
				  ui_new_size > UI_PART_MIN);
		draw_small_button(288, UI_PART_FREE_Y + 3, "+",
				  ui_new_size + UI_PART_STEP <=
				  part_max_gap());
		return;
	}

	lcd_text("LIBRE", 18, UI_PART_FREE_Y + 4, UI_MUTED, UI_PANEL2);
	format_size(free_space, buf, sizeof(buf));
	lcd_text(buf, 130, UI_PART_FREE_Y + 4, UI_TEXT, UI_PANEL2);

	if (free_space == 0)
		text_clip("Sin espacio", 214, UI_PART_FREE_Y + 4, 11,
			  UI_DANGER, UI_PANEL2);
	else if (part_can_create())
		text_clip("Disponible", 214, UI_PART_FREE_Y + 4, 11,
			  UI_MUTED, UI_PANEL2);
	else if (free_space < UI_PART_MIN)
		text_clip("Min 1 MB", 214, UI_PART_FREE_Y + 4, 11,
			  UI_WARN, UI_PANEL2);
	else
		text_clip("Sin hueco", 214, UI_PART_FREE_Y + 4, 11,
			  UI_WARN, UI_PANEL2);
}

static void draw_partition_status(void)
{
	char sz[32];
	char fz[32];
	char line[64];
	const struct ui_part *p = (ui_part_sel >= 0 &&
				   ui_part_sel < ui_part_count) ?
				  &ui_parts[ui_part_sel] : NULL;

	if (ui_creating) {
		format_size(ui_new_size, sz, sizeof(sz));
		format_size(part_max_gap(), fz, sizeof(fz));
		snprintf(line, sizeof(line), "Nuevo: %s  max %s",
			 sz, fz);
		text_clip(line, 4, 324, 39, UI_ACCENT2, UI_BG);
		return;
	}

	format_size(p != NULL ? p->size : 0, sz, sizeof(sz));
	format_size(parts_free(), fz, sizeof(fz));
	snprintf(line, sizeof(line), "Sel: %s  %s  Libre %s%s",
		 p != NULL ? p->name : "-", sz, fz,
		 ui_parts_source == 1 ? " SD" :
		 ui_parts_source == 2 ? " FL" : "");
	text_clip(line, 4, 324, 39, UI_MUTED, UI_BG);
}

static void draw_partition_actions(void)
{
	if (ui_creating) {
		bool can = part_can_create() &&
			   ui_new_size >= UI_PART_MIN &&
			   ui_new_size <= part_max_gap();

		draw_button(10, 348, 90, 38, "Crear", true, can);
		draw_button(110, 348, 90, 38, "Cancelar", false, true);
		draw_button(210, 348, 100, 38, "Max", false,
			    ui_new_size < part_max_gap());
		return;
	}

	draw_button(10, 348, 90, 38, "Nuevo", false, part_can_create());
	draw_button(110, 348, 90, 38, "Borrar", false,
		    ui_part_count > 1);
	draw_button(210, 348, 100, 38, "Unir", false, part_can_merge());
}

static void draw_partition_note(void)
{
	if (ui_creating) {
		text_center("Elige tamano con - / + y toca Crear", 456,
			    UI_ACCENT2, UI_BG);
	} else if (ui_confirm == 1) {
		text_center("Toca Borrar otra vez para confirmar", 456,
			    UI_DANGER, UI_BG);
	} else if (ui_confirm == 2) {
		text_center("Toca Unir otra vez para confirmar", 456,
			    UI_DANGER, UI_BG);
	} else if (ui_confirm == 3) {
		char fz[32];
		char msg[64];

		if (parts_free() == 0) {
			snprintf(msg, sizeof(msg), "Sin espacio libre");
		} else {
			format_size(parts_free(), fz, sizeof(fz));
			snprintf(msg, sizeof(msg), "Libre %s: usa + o Unir",
				 fz);
		}
		text_center(msg, 456, UI_WARN, UI_BG);
	} else {
		text_center("Ajusta con - / + o Nuevo/Borrar/Unir", 456,
			    UI_WARN, UI_BG);
	}
}

static void draw_partitions(void)
{
	draw_bg();
	draw_header("Flash 16 MB", "Mapa", UI_ACCENT2);
	text_scale_center("Particiones", 52, 2, UI_TEXT, UI_BG);

	draw_partition_map();
	draw_partition_legend();
	draw_partition_rows();
	draw_partition_free();
	draw_partition_status();
	draw_partition_actions();

	draw_button(10, 406, 88, 42, "Volver", false, true);
	draw_button(104, 406, 104, 42, "Activar", false, !ui_creating);
	draw_button(214, 406, 96, 42, "Arrancar", true, !ui_creating);

	draw_partition_note();
}

static void part_begin_create(void)
{
	uint32_t max = part_max_gap();

	ui_creating = true;
	ui_confirm = 0;
	ui_new_size = (max > UI_PART_DEFAULT) ? UI_PART_DEFAULT : max;
	if (ui_new_size < UI_PART_MIN)
		ui_new_size = UI_PART_MIN;
}

static void part_move_sel(int delta)
{
	int n = ui_part_sel + delta;

	if (n < 0 || n >= ui_part_count)
		return;
	ui_part_sel = n;
	part_ensure_visible();
}

static int partitions_screen(void)
{
	int x, y;
	int i;

	ui_confirm = 0;
	ui_creating = false;
	draw_partitions();
	for (;;) {
		if (!wait_tap(&x, &y))
			continue;

		if (x >= 10 && x < 98 && y >= 406 && y < 448) {
			ui_confirm = 0;
			return UI_ACT_BACK;
		}

		if (x >= 104 && x < 208 && y >= 406 && y < 448) {
			if (ui_creating)
				continue;
			ui_confirm = 0;
			ui_active_part = ui_part_sel;
			save_active();
			draw_partitions();
			continue;
		}

		if (x >= 214 && x < 310 && y >= 406 && y < 448) {
			if (ui_creating)
				continue;
			ui_confirm = 0;
			ui_active_part = ui_part_sel;
			save_active();
			return UI_ACT_BOOT;
		}

		if (x >= 302 && x < 320 && y >= UI_PART_ROW_Y &&
		    y < UI_PART_ROW_Y + 18) {
			ui_confirm = 0;
			part_move_sel(-1);
			draw_partitions();
			continue;
		}
		if (x >= 302 && x < 320 &&
		    y >= UI_PART_ROW_Y + 2 * UI_PART_ROW_H &&
		    y < UI_PART_ROW_Y + 2 * UI_PART_ROW_H + 18) {
			ui_confirm = 0;
			part_move_sel(1);
			draw_partitions();
			continue;
		}

		if (ui_creating) {
			if (x >= 10 && x < 100 && y >= 348 && y < 386) {
				if (part_can_create() &&
				    ui_new_size >= UI_PART_MIN &&
				    ui_new_size <= part_max_gap() &&
				    part_create(ui_new_size)) {
					ui_creating = false;
					draw_partitions();
				}
				continue;
			}
			if (x >= 110 && x < 200 && y >= 348 && y < 386) {
				ui_creating = false;
				draw_partitions();
				continue;
			}
			if (x >= 210 && x < 310 && y >= 348 && y < 386) {
				uint32_t max = part_max_gap();

				ui_new_size = max;
				if (ui_new_size < UI_PART_MIN)
					ui_new_size = UI_PART_MIN;
				draw_partitions();
				continue;
			}
			if (y >= UI_PART_FREE_Y &&
			    y < UI_PART_FREE_Y + 24) {
				if (x >= 266 && x < 286 &&
				    ui_new_size > UI_PART_MIN) {
					ui_new_size -= UI_PART_STEP;
					draw_partitions();
					continue;
				}
				if (x >= 288 && x < 308 &&
				    ui_new_size + UI_PART_STEP <=
				    part_max_gap()) {
					ui_new_size += UI_PART_STEP;
					draw_partitions();
					continue;
				}
			}
		} else {
			if (x >= 10 && x < 100 && y >= 348 && y < 386) {
				ui_confirm = 0;
				if (part_can_create()) {
					part_begin_create();
					draw_partitions();
				} else {
					ui_confirm = 3;
					draw_partitions();
				}
				continue;
			}
			if (x >= 110 && x < 200 && y >= 348 && y < 386) {
				if (ui_part_count > 1) {
					if (ui_confirm == 1) {
						part_delete();
						ui_confirm = 0;
					} else {
						ui_confirm = 1;
					}
					draw_partitions();
				} else {
					ui_confirm = 0;
					draw_partitions();
				}
				continue;
			}
			if (x >= 210 && x < 310 && y >= 348 && y < 386) {
				if (part_can_merge()) {
					if (ui_confirm == 2) {
						part_merge();
						ui_confirm = 0;
					} else {
						ui_confirm = 2;
					}
					draw_partitions();
				} else {
					ui_confirm = 0;
					draw_partitions();
				}
				continue;
			}
			if (y >= UI_PART_FREE_Y &&
			    y < UI_PART_FREE_Y + 24) {
				ui_confirm = 0;
				if (part_can_create()) {
					part_begin_create();
					draw_partitions();
				} else {
					ui_confirm = 3;
					draw_partitions();
				}
				continue;
			}
		}

		/* Cualquier otro toque cancela una confirmacion pendiente. */
		if (ui_confirm != 0) {
			ui_confirm = 0;
			draw_partitions();
		}

		part_ensure_visible();
		for (i = 0; i < UI_PART_VISIBLE; i++) {
			int ry = UI_PART_ROW_Y + i * UI_PART_ROW_H;
			int idx = ui_part_top + i;

			if (idx >= ui_part_count)
				break;
			if (y < ry || y >= ry + 40)
				continue;

			if (!ui_creating && idx == ui_part_sel &&
			    x >= 258 && x < 276 &&
			    y >= ry + 8 && y < ry + 32) {
				part_size_adjust(-1);
				draw_partitions();
				break;
			}
			if (!ui_creating && idx == ui_part_sel &&
			    x >= 278 && x < 296 &&
			    y >= ry + 8 && y < ry + 32) {
				part_size_adjust(1);
				draw_partitions();
				break;
			}
			if (x >= 10 && x < 300) {
				ui_part_sel = idx;
				part_ensure_visible();
				draw_partitions();
				break;
			}
		}
	}
}

/* ------------------------------------------------------------------ *
 * Flash progress
 * ------------------------------------------------------------------ */

static void draw_step_line(int y, const char *tag, uint16_t tc,
			   const char *text)
{
	lcd_text(tag, 20, y, tc, UI_PANEL);
	text_clip(text, 60, y, 30, UI_TEXT, UI_PANEL);
}

static void draw_steps(enum ui_stage stage)
{
	lcd_fill_rect(20, 284, 280, 70, UI_PANEL);

	draw_step_line(284, stage >= UI_ST_ERASE ? "[OK]" : "[..]",
		       stage >= UI_ST_ERASE ? UI_ACCENT : UI_WARN,
		       stage >= UI_ST_ERASE ? "Imagen abierta" :
		       "Abriendo imagen...");

	draw_step_line(302,
		       stage >= UI_ST_WRITE ? "[OK]" :
		       (stage == UI_ST_ERASE ? "[..]" : "[  ]"),
		       stage >= UI_ST_WRITE ? UI_ACCENT :
		       (stage == UI_ST_ERASE ? UI_WARN : UI_MUTED),
		       stage >= UI_ST_WRITE ? "Sectores borrados" :
		       "Borrando sectores...");

	draw_step_line(320,
		       stage >= UI_ST_VERIFY ? "[OK]" :
		       (stage == UI_ST_WRITE ? "[..]" : "[  ]"),
		       stage >= UI_ST_VERIFY ? UI_ACCENT :
		       (stage == UI_ST_WRITE ? UI_WARN : UI_MUTED),
		       stage >= UI_ST_VERIFY ? "Bloques escritos" :
		       "Escribiendo bloques...");

	draw_step_line(338,
		       stage >= UI_ST_DONE ? "[OK]" :
		       (stage == UI_ST_VERIFY ? "[..]" : "[  ]"),
		       stage >= UI_ST_DONE ? UI_ACCENT :
		       (stage == UI_ST_VERIFY ? UI_WARN : UI_MUTED),
		       stage >= UI_ST_DONE ? "CRC verificado" :
		       "Verificando CRC...");
}

static void draw_flash_screen(const char *name, uint32_t size,
			      const struct ui_part *part)
{
	char buf[96];
	char sz[32];

	draw_bg();
	draw_header("Modo Flash", part != NULL ? part->name : "No apagar",
		    UI_WARN);

	fill_round(124, 60, 72, 72, 18, UI_LINE);
	fill_round(125, 61, 70, 70, 17, RGB565(12, 30, 45));
	text_scale_center("FW", 80, 2, UI_ACCENT2, RGB565(12, 30, 45));
	text_scale_center("Flasheando imagen", 148, 2, UI_TEXT, UI_BG);
	snprintf(buf, sizeof(buf), "Escribiendo en 0x%06x",
		 (unsigned)(part != NULL ? part->offset : UI_FW_OFFSET));
	text_center(buf, 184, UI_MUTED, UI_BG);

	fill_round(10, 208, 300, 150, 8, UI_LINE);
	fill_round(11, 209, 298, 148, 7, UI_PANEL);
	lcd_text("Progreso", 20, 218, UI_MUTED, UI_PANEL);
	text_right(name, 302, 218, 18, UI_TEXT, UI_PANEL);
	fill_round(20, 240, 280, 14, 7, UI_LINE);
	fill_round(21, 241, 278, 12, 6, UI_TRACK);
	lcd_fill_rect(20, 260, 100, 16, UI_PANEL);
	lcd_fill_rect(140, 260, 162, 16, UI_PANEL);
	lcd_text("0%", 20, 260, UI_ACCENT, UI_PANEL);
	format_size(size, sz, sizeof(sz));
	snprintf(buf, sizeof(buf), "0 KB / %s", sz);
	text_right(buf, 302, 260, 22, UI_MUTED, UI_PANEL);

	ui_last_stage = UI_ST_OPEN;
	draw_steps(UI_ST_OPEN);

	fill_round(10, 368, 300, 28, 8, UI_WARN);
	fill_round(11, 369, 298, 26, 7, UI_WARNBG);
	text_center_in("No apagues ni desconectes", 10, 368, 300, 28,
		       UI_WARN, UI_WARNBG);
}

static void flash_update(int pct, uint32_t done, uint32_t total,
			 enum ui_stage stage)
{
	char buf[96];
	char a[32];
	char b[32];
	int w;

	if (pct < 0)
		pct = 0;
	if (pct > 100)
		pct = 100;

	w = (278 * pct) / 100;
	lcd_fill_rect(21, 241, 278, 12, UI_TRACK);
	if (w > 0)
		lcd_fill_rect(21, 241, w, 12, UI_ACCENT2);

	lcd_fill_rect(20, 260, 100, 16, UI_PANEL);
	snprintf(buf, sizeof(buf), "%d%%", pct);
	lcd_text(buf, 20, 260, UI_ACCENT, UI_PANEL);

	format_size(done, a, sizeof(a));
	format_size(total, b, sizeof(b));
	snprintf(buf, sizeof(buf), "%s / %s", a, b);
	lcd_fill_rect(140, 260, 162, 16, UI_PANEL);
	text_right(buf, 302, 260, 22, UI_MUTED, UI_PANEL);

	if (stage != ui_last_stage) {
		draw_steps(stage);
		ui_last_stage = stage;
	}
}

static void draw_done(uint32_t crc, const struct ui_part *part)
{
	char buf[64];

	draw_bg();
	draw_header("Modo Flash", "Completado", UI_ACCENT);

	fill_round(124, 60, 72, 72, 36, UI_ACCENT);
	fill_round(126, 62, 68, 68, 34, RGB565(12, 40, 30));
	text_scale_center("OK", 72, 3, UI_ACCENT, RGB565(12, 40, 30));

	text_scale_center("Flasheo completado", 150, 2, UI_ACCENT, UI_BG);
	snprintf(buf, sizeof(buf), "CRC32 %08x OK", (unsigned)crc);
	text_center(buf, 190, UI_MUTED, UI_BG);
	snprintf(buf, sizeof(buf), "Firmware listo en 0x%06x",
		 (unsigned)(part != NULL ? part->offset : UI_FW_OFFSET));
	text_center(buf, 216, UI_TEXT, UI_BG);

	draw_button(10, 406, 144, 42, "Volver", false, true);
	draw_button(166, 406, 144, 42, "Arrancar", true, true);
	text_center("Arrancar inicia el firmware", 456, UI_MUTED, UI_BG);
}

static void draw_error(const char *msg, const char *name)
{
	draw_bg();
	draw_header("Modo Flash", "Error", UI_DANGER);

	fill_round(124, 60, 72, 72, 18, UI_DANGER);
	fill_round(126, 62, 68, 68, 16, RGB565(44, 18, 24));
	text_scale_center("!!", 66, 4, UI_DANGER, RGB565(44, 18, 24));

	text_scale_center("Error de flasheo", 150, 2, UI_DANGER, UI_BG);
	text_center(msg, 190, UI_TEXT, UI_BG);
	if (name != NULL)
		text_center(name, 216, UI_MUTED, UI_BG);

	draw_button(10, 406, 300, 42, "Volver", true, true);
	text_center("Revisa la imagen y la SD", 456, UI_MUTED, UI_BG);
}

static int flash_error(const char *msg, const char *name)
{
	int x, y;

	draw_error(msg, name);
	for (;;) {
		wait_tap(&x, &y);
		if (x >= 10 && x < 310 && y >= 406 && y < 448)
			return UI_ACT_BACK;
	}
}

static int flash_selected(void)
{
	const struct ui_file *f;
	const struct ui_part *part = active_part();
	char path[FS_PATH_MAX];
	void *fp;
	uint8_t *buf;
	uint32_t fsize, done, crc, crc_flash, erase_len, erased;
	long sz;
	int x, y, last_pct;

	if (ui_file_count == 0 || ui_sel < 0 || ui_sel >= ui_file_count)
		return UI_ACT_BACK;

	f = &ui_files[ui_sel];
	if (f->size == 0 || part == NULL)
		return UI_ACT_BACK;

	snprintf(path, sizeof(path), "/boot/%s", f->name);
	printf("bootui: flash %s -> 0x%06x\n", path,
	       (unsigned)part->offset);

	draw_flash_screen(f->name, f->size, part);
	flash_update(0, 0, f->size, UI_ST_OPEN);

	fp = fl_fopen(path, "r");
	if (fp == NULL)
		return flash_error("No se pudo abrir la imagen", f->name);

	fl_fseek(fp, 0, SEEK_END);
	sz = fl_ftell(fp);
	fl_fseek(fp, 0, SEEK_SET);
	if (sz <= 0) {
		fl_fclose(fp);
		return flash_error("Imagen vacia o ilegible", f->name);
	}

	fsize = (uint32_t)sz;
	if (fsize > part->size) {
		fl_fclose(fp);
		return flash_error("La imagen no cabe en la particion",
				   f->name);
	}

	if (flashInit() != 0) {
		fl_fclose(fp);
		return flash_error("No se pudo iniciar la flash", f->name);
	}

	flash_update(0, 0, fsize, UI_ST_ERASE);
	erase_len = (fsize + FLASH_SECTOR_SIZE - 1u) &
		    ~(FLASH_SECTOR_SIZE - 1u);
	erased = 0;
	while (erased < erase_len) {
		uint32_t chunk = erase_len - erased;

		if (chunk > 64u * 1024u)
			chunk = 64u * 1024u;
		if (flashErase(part->offset + erased, chunk) != 0) {
			fl_fclose(fp);
			return flash_error("Error al borrar la flash", f->name);
		}
		erased += chunk;
		flash_update((int)((erased * 15u) / erase_len), 0, fsize,
			     UI_ST_ERASE);
	}

	buf = kmalloc(4096);
	if (buf == NULL) {
		fl_fclose(fp);
		return flash_error("Sin memoria", f->name);
	}

	crc = 0xFFFFFFFFu;
	done = 0;
	last_pct = -1;
	flash_update(15, 0, fsize, UI_ST_WRITE);
	while (done < fsize) {
		uint32_t n = fsize - done;
		int got, pct;

		if (n > 4096u)
			n = 4096u;

		got = fl_fread(buf, 1, (int)n, fp);
		if (got != (int)n) {
			kfree(buf);
			fl_fclose(fp);
			return flash_error("Error leyendo la imagen", f->name);
		}

		crc = flashCrc32Update(crc, buf, n);
		if (flashWrite(part->offset + done, buf, n) != 0) {
			kfree(buf);
			fl_fclose(fp);
			return flash_error("Error escribiendo la flash",
					   f->name);
		}

		done += n;
		pct = 15 + (int)((done * 75u) / fsize);
		if (pct != last_pct || done == fsize) {
			flash_update(pct, done, fsize, UI_ST_WRITE);
			last_pct = pct;
		}
	}

	crc ^= 0xFFFFFFFFu;
	kfree(buf);
	fl_fclose(fp);

	flash_update(92, fsize, fsize, UI_ST_VERIFY);
	crc_flash = flashCrc32(part->offset, fsize);
	if (crc_flash != crc) {
		printf("bootui: crc %08x != %08x\n", (unsigned)crc,
		       (unsigned)crc_flash);
		return flash_error("CRC no coincide", f->name);
	}

	flash_update(100, fsize, fsize, UI_ST_DONE);
	printf("bootui: flash ok crc=%08x at 0x%06x\n", (unsigned)crc,
	       (unsigned)part->offset);

	draw_done(crc, part);
	for (;;) {
		wait_tap(&x, &y);
		if (x >= 10 && x < 154 && y >= 406 && y < 448)
			return UI_ACT_BACK;
		if (x >= 166 && x < 310 && y >= 406 && y < 448)
			return UI_ACT_BOOT;
	}
}

static void boot_firmware(void)
{
	const struct ui_part *p = active_part();
	char buf[48];
	uint32_t offset = (p != NULL) ? p->offset : UI_FW_OFFSET;

	lcd_fill(UI_BG);
	if (p != NULL)
		snprintf(buf, sizeof(buf), "Arrancando %s...", p->name);
	else
		snprintf(buf, sizeof(buf), "Arrancando firmware...");
	text_center(buf, 232, UI_ACCENT, UI_BG);
	msleep(300);
	flash_jump(offset);
}

/* ------------------------------------------------------------------ *
 * Task entry
 * ------------------------------------------------------------------ */

static void bootui(void)
{
	if (lcd_init() < 0) {
		printf("bootui: no LCD, booting firmware\n");
		boot_firmware();
		return;
	}

	touch_init();
	load_parts();
	load_active();
	printf("bootui: lcd=%d touch=%d parts=%d active=%d\n",
	       lcd_present(), touch_present(), ui_part_count,
	       ui_active_part);

	for (;;) {
		if (!splash_screen())
			boot_firmware();

		for (;;) {
			int act = manager_screen();

			if (act == UI_ACT_BACK)
				break;

			if (act == UI_ACT_PARTS) {
				int r = partitions_screen();

				if (r == UI_ACT_BOOT)
					boot_firmware();
				continue;
			}

			if (act == UI_ACT_FLASH) {
				int r = flash_selected();

				if (r == UI_ACT_BOOT)
					boot_firmware();
			}
		}
	}
}
REGISTER_TASK(bootui, 0, DEFAULT_PRIORITY - 1, 16384);
