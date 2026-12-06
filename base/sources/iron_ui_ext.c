#include "iron_draw.h"
#include "iron_string.h"
#include "iron_system.h"
#include "iron_ui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int          _ELEMENT_OFFSET               = 0;
static int          _BUTTON_COL                   = 0;
static bool         _SHADOWS                      = false;
static int          text_area_selection_start     = -1;
static int          text_area_selection_start_col = 0;
static double       text_area_last_click_time     = 0.0;
static int          text_area_last_click_line     = -1;
static int          text_area_clicks              = 0;
static ui_id_t      text_area_drag_id             = 0;
static int          text_area_anchor_line         = 0;
static int          text_area_anchor_col          = 0;
static int          text_area_caret_line          = 0;
static int          text_area_caret_col           = 0;
static int          text_area_wrap_cursor         = 0;
static int          text_area_wrap_anchor         = 0;
bool                ui_text_area_line_numbers     = false;
float               ui_text_area_min_h            = 0.0;
bool                ui_text_area_wrap_line_breaks = false; // Return adds a line break to word wrapped text instead of only ending the edit
bool                ui_text_area_scroll_past_end  = false;
ui_text_coloring_t *ui_text_area_coloring         = NULL;
char               *ui_text_area_search           = NULL;
bool (*ui_picker_button)(void)                    = NULL;

float ui_dist(float x1, float y1, float x2, float y2) {
	float vx = x1 - x2;
	float vy = y1 - y2;
	return sqrtf(vx * vx + vy * vy);
}

float ui_fract(float f) {
	return f - (int)f;
}

float ui_mix(float x, float y, float a) {
	return x * (1.0 - a) + y * a;
}

float ui_clamp(float x, float min_val, float max_val) {
	return fmin(fmax(x, min_val), max_val);
}

float ui_step(float edge, float x) {
	return x < edge ? 0.0 : 1.0;
}

static const float kx = 1.0;
static const float ky = 2.0 / 3.0;
static const float kz = 1.0 / 3.0;
static const float kw = 3.0;
void               ui_hsv_to_rgb(float cr, float cg, float cb, float *out) {
	float px = fabs(ui_fract(cr + kx) * 6.0 - kw);
	float py = fabs(ui_fract(cr + ky) * 6.0 - kw);
	float pz = fabs(ui_fract(cr + kz) * 6.0 - kw);
	out[0]   = cb * ui_mix(kx, ui_clamp(px - kx, 0.0, 1.0), cg);
	out[1]   = cb * ui_mix(kx, ui_clamp(py - kx, 0.0, 1.0), cg);
	out[2]   = cb * ui_mix(kx, ui_clamp(pz - kx, 0.0, 1.0), cg);
}

static const float Kx = 0.0;
static const float Ky = -1.0 / 3.0;
static const float Kz = 2.0 / 3.0;
static const float Kw = -1.0;
static const float e  = 1.0e-10;
void               ui_rgb_to_hsv(float cr, float cg, float cb, float *out) {
	float px = ui_mix(cb, cg, ui_step(cb, cg));
	float py = ui_mix(cg, cb, ui_step(cb, cg));
	float pz = ui_mix(Kw, Kx, ui_step(cb, cg));
	float pw = ui_mix(Kz, Ky, ui_step(cb, cg));
	float qx = ui_mix(px, cr, ui_step(px, cr));
	float qy = ui_mix(py, py, ui_step(px, cr));
	float qz = ui_mix(pw, pz, ui_step(px, cr));
	float qw = ui_mix(cr, px, ui_step(px, cr));
	float d  = qx - fmin(qw, qy);
	out[0]   = fabs(qz + (qw - qy) / (6.0 * d + e));
	out[1]   = d / (qx + e);
	out[2]   = qx;
}

float ui_float_input(float *value, char *label, int align, float precision) {
	char buffer[256];
	snprintf(buffer, sizeof(buffer), "%f", round(*value * precision) / precision);
	char   *text = buffer;
	ui_id_t id   = ui_widget_id(value, UI_ID_FLOAT_INPUT);
	ui_push_id(id);
	ui_set_next_id(1);
	ui_text_input(&text, label, align, true, false);
	if (ui_item_changed())
		*value = ui_parse_float(text);
	if (text != buffer)
		free(text);
	ui_pop_id();
	return *value;
}

int ui_slider_int(int *value, char *text, float from, float to, bool filled, bool display_value, int align, bool text_edit) {
	ui_t *current = ui_get_current();
	float f       = *value;
	if (current->next_id == 0)
		ui_set_next_id((ui_id_t)value); // Keep the id of the int instead of the temporary float
	ui_slider(&f, text, from, to, filled, 1, display_value, align, text_edit);
	*value = (int)f;
	return *value;
}

int ui_inline_radio(int *value, string_array_t *texts, int align) {
	ui_t *current         = ui_get_current();
	current->item_changed = false;

	if (!ui_is_visible(UI_ELEMENT_H())) {
		ui_end_element();
		ui_record_change();
		return (*value);
	}
	float step    = current->_w / texts->length;
	int   hovered = -1;
	if (ui_get_hover(UI_ELEMENT_H())) {
		int ix = current->input_x - current->_x - current->_window_x;
		for (int i = 0; i < texts->length; ++i) {
			if (ix < i * step + step) {
				hovered = i;
				break;
			}
		}
	}
	if (ui_get_released(UI_ELEMENT_H())) {
		(*value)              = hovered;
		current->item_changed = current->changed = true;
	}
	else {
		current->item_changed = false;
	}

	ui_theme_t *theme = ui_get_current()->ops->theme;
	for (int i = 0; i < texts->length; ++i) {
		if ((*value) == i) {
			draw_set_color(theme->HIGHLIGHT_COL);
			if (!current->enabled) {
				ui_fade_color(0.25);
			}
			ui_draw_rect(true, true, current->_x + step * i, current->_y + current->button_offset_y, step, UI_BUTTON_H());
		}
		else if (hovered == i) {
			draw_set_color(theme->BUTTON_COL);
			if (!current->enabled) {
				ui_fade_color(0.25);
			}
			ui_draw_rect(false, true, current->_x + step * i, current->_y + current->button_offset_y, step, UI_BUTTON_H());
		}
		draw_set_color(theme->TEXT_COL); // Text
		current->_x += step * i;
		float _w    = current->_w;
		current->_w = (int)step;
		ui_draw_string(texts->buffer[i], theme->TEXT_OFFSET, 0, align, true);
		current->_x -= step * i;
		current->_w = _w;
	}
	ui_end_element();
	ui_record_change();
	return (*value);
}

uint8_t ui_color_r(uint32_t color) {
	return (color & 0x00ff0000) >> 16;
}

uint8_t ui_color_g(uint32_t color) {
	return (color & 0x0000ff00) >> 8;
}

uint8_t ui_color_b(uint32_t color) {
	return (color & 0x000000ff);
}

uint8_t ui_color_a(uint32_t color) {
	return (color) >> 24;
}

uint32_t ui_color(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
	return (a << 24) | (r << 16) | (g << 8) | b;
}

bool _ui_picker_button() {
	return ui_button("P", UI_ALIGN_CENTER, "");
}

static gpu_texture_t *ui_color_wheel_texture = NULL;

static gpu_texture_t *ui_color_wheel_get_texture() {
	if (ui_color_wheel_texture != NULL) {
		return ui_color_wheel_texture;
	}
	int      w      = 360;
	int      h      = 270;
	float    radius = 127.0;
	uint8_t *pixels = (uint8_t *)malloc(w * h * 4);
	for (int y = 0; y < h; ++y) {
		for (int x = 0; x < w; ++x) {
			float dx   = x + 0.5 - w / 2.0;
			float dy   = y + 0.5 - h / 2.0;
			float dist = sqrtf(dx * dx + dy * dy);
			float hue  = atan2f(-dx, dy) / (IRON_PI * 2.0); // Red at the bottom, matches mouse picking
			if (hue < 0) {
				hue += 1.0;
			}
			float rgb[3];
			ui_hsv_to_rgb(hue, ui_clamp(dist / radius, 0.0, 1.0), 1.0, rgb);
			uint8_t *p = pixels + (y * w + x) * 4;
			p[0]       = round(rgb[0] * 255.0);
			p[1]       = round(rgb[1] * 255.0);
			p[2]       = round(rgb[2] * 255.0);
			p[3]       = round(ui_clamp(radius - dist + 0.5, 0.0, 1.0) * 255.0);
		}
	}
	ui_color_wheel_texture = (gpu_texture_t *)malloc(sizeof(gpu_texture_t));
	gpu_texture_init_from_bytes(ui_color_wheel_texture, pixels, w, h, GPU_TEXTURE_FORMAT_RGBA32, false);
	free(pixels);
	return ui_color_wheel_texture;
}

static gpu_texture_t *ui_color_wheel_gradient_texture = NULL;

static gpu_texture_t *ui_color_wheel_gradient_get_texture() {
	if (ui_color_wheel_gradient_texture != NULL) {
		return ui_color_wheel_gradient_texture;
	}
	int      w      = 360;
	int      h      = 270;
	int      x0     = 323;
	int      x1     = 350;
	int      y0     = 8;
	int      y1     = 261;
	uint8_t *pixels = (uint8_t *)calloc(w * h * 4, 1);
	for (int y = y0; y <= y1; ++y) {
		for (int x = x0; x <= x1; ++x) {
			bool     border = x == x0 || x == x1 || y == y0 || y == y1;
			float    val    = 1.0 - (y - (y0 + 1)) / (float)(y1 - y0 - 2);
			uint8_t *p      = pixels + (y * w + x) * 4;
			p[0] = p[1] = p[2] = border ? 0 : round(val * 255.0);
			p[3]               = 255;
		}
	}
	ui_color_wheel_gradient_texture = (gpu_texture_t *)malloc(sizeof(gpu_texture_t));
	gpu_texture_init_from_bytes(ui_color_wheel_gradient_texture, pixels, w, h, GPU_TEXTURE_FORMAT_RGBA32, false);
	free(pixels);
	return ui_color_wheel_gradient_texture;
}

int ui_color_wheel(uint32_t *value, ui_color_state_t *state, bool alpha, float w, float h, bool color_preview, void (*picker)(void *), void *data) {
	ui_t   *current  = ui_get_current();
	ui_id_t id       = ui_widget_id(value, UI_ID_COLOR);
	current->next_id = 0;
	ui_push_id(id);
	bool wheel_changed   = false;
	bool channel_changed = false;
	if (w < 0) {
		w = current->_w;
	}

	float r = ui_color_r((*value)) / 255.0f;
	float g = ui_color_g((*value)) / 255.0f;
	float b = ui_color_b((*value)) / 255.0f;
	if (fabs(state->red - r) > 0.01 || fabs(state->green - g) > 0.01 || fabs(state->blue - b) > 0.01) {
		state->red   = r;
		state->green = g;
		state->blue  = b;
		float hsv[3];
		ui_rgb_to_hsv(r, g, b, hsv);
		if (hsv[1] > 0)
			state->hue = hsv[0];
		state->sat = hsv[1];
		state->val = hsv[2];
	}

	// Wheel
	float px     = current->_x;
	float py     = current->_y;
	bool  scroll = current->current_window != 0 ? current->current_window->scroll_enabled : false;
	if (!scroll) {
		w -= UI_SCROLL_W();
		px += UI_SCROLL_W() / 2.0;
	}
	float _x    = current->_x;
	float _y    = current->_y;
	float _w    = current->_w;
	current->_w = (int)(28.0 * UI_SCALE());
	if (ui_picker_button == NULL) {
		ui_picker_button = &_ui_picker_button;
	}
	if (picker != 0 && ui_picker_button()) {
		(*picker)(data);
		current->changed = false;
		wheel_changed    = false;
		ui_pop_id();
		current->item_changed = wheel_changed;
		ui_record_change();
		return (*value);
	}
	current->_x = _x;
	current->_y = _y;
	current->_w = _w;

	ui_theme_t    *theme   = current->ops->theme;
	uint32_t       col     = ui_color(round(state->val * 255.0f), round(state->val * 255.0f), round(state->val * 255.0f), 255);
	gpu_texture_t *wheel   = ui_color_wheel_get_texture();
	float          wheel_h = wheel->height * (w / wheel->width);
	ui_image(wheel, col, wheel_h - 2);

	// Picker
	float ph      = current->_y - py;
	float ox      = px + w / 2.0;
	float oy      = py + ph / 2.0;
	float cw      = w * 0.7;
	float cwh     = cw / 2.0;
	float cx      = ox;
	float cy      = oy + state->sat * cwh; // Sat is distance from center
	float grad_tx = px + 0.897 * w;
	float grad_ty = oy - cwh;
	float grad_w  = 0.0777 * w;
	float grad_h  = cw;
	// Rotate around origin by hue
	float theta = state->hue * (IRON_PI * 2.0);
	float cx2   = cos(theta) * (cx - ox) - sin(theta) * (cy - oy) + ox;
	float cy2   = sin(theta) * (cx - ox) + cos(theta) * (cy - oy) + oy;
	cx          = cx2;
	cy          = cy2;

	current->_x = px - (scroll ? 0 : UI_SCROLL_W() / 2.0);
	current->_y = py;
	ui_image(ui_color_wheel_gradient_get_texture(), 0xffffffff, wheel_h);

	draw_set_color(0xff000000);
	draw_filled_rect(cx - 3.0 * UI_SCALE(), cy - 3.0 * UI_SCALE(), 6.0 * UI_SCALE(), 6.0 * UI_SCALE());
	draw_set_color(0xffffffff);
	draw_filled_rect(cx - 2.0 * UI_SCALE(), cy - 2.0 * UI_SCALE(), 4.0 * UI_SCALE(), 4.0 * UI_SCALE());

	draw_set_color(0xff000000);
	draw_filled_rect(grad_tx + grad_w / 2.0 - 3.0 * UI_SCALE(), grad_ty + (1.0 - state->val) * grad_h - 3.0 * UI_SCALE(), 6.0 * UI_SCALE(), 6.0 * UI_SCALE());
	draw_set_color(0xffffffff);
	draw_filled_rect(grad_tx + grad_w / 2.0 - 2.0 * UI_SCALE(), grad_ty + (1.0 - state->val) * grad_h - 2.0 * UI_SCALE(), 4.0 * UI_SCALE(), 4.0 * UI_SCALE());

	float a = ui_color_a((*value)) / 255.0f;
	if (alpha) {
		state->alpha = a;
		a            = ui_slider(&state->alpha, "Alpha", 0.0, 1.0, true, 100, true, UI_ALIGN_LEFT, true);
		wheel_changed |= ui_item_changed();
	}

	// Mouse picking for color wheel
	float gx = ox + current->_window_x;
	float gy = oy + current->_window_y;
	if (current->input_started && ui_input_in_rect(gx - cwh, gy - cwh, cw, cw)) {
		current->color_wheel_id = id;
	}
	if (current->input_released && current->color_wheel_id == id) {
		current->color_wheel_id = 0;
		wheel_changed = current->changed = true;
	}
	if (current->input_down && current->color_wheel_id == id) {
		state->sat  = fmin(ui_dist(gx, gy, current->input_x, current->input_y), cwh) / cwh;
		float angle = atan2(current->input_x - gx, current->input_y - gy);
		if (angle < 0) {
			angle = IRON_PI + (IRON_PI - fabs(angle));
		}
		angle         = IRON_PI * 2.0 - angle;
		state->hue    = angle / (IRON_PI * 2.0);
		wheel_changed = current->changed = true;
	}
	// Mouse picking for val
	if (current->input_started && ui_input_in_rect(grad_tx + current->_window_x, grad_ty + current->_window_y, grad_w, grad_h)) {
		current->color_gradient_id = id;
	}
	if (current->input_released && current->color_gradient_id == id) {
		current->color_gradient_id = 0;
		wheel_changed = current->changed = true;
	}
	if (current->input_down && current->color_gradient_id == id) {
		state->val    = fmax(0.01, fmin(1.0, 1.0 - (current->input_y - grad_ty - current->_window_y) / grad_h));
		wheel_changed = current->changed = true;
	}

	// Save as rgb
	ui_hsv_to_rgb(state->hue, state->sat, state->val, &state->red);
	(*value) = ui_color(round(state->red * 255.0), round(state->green * 255.0), round(state->blue * 255.0), round(a * 255.0));

	if (color_preview) {
		ui_swatch((*value));
	}

	char          *strings[] = {"RGB", "HSV", "Hex"};
	string_array_t car;
	car.buffer = strings;
	car.length = 3;
	int pos    = ui_inline_radio(&state->mode, &car, UI_ALIGN_LEFT);

	if (pos == 0) {
		ui_slider(&state->red, "R", 0, 1, true, 100, true, UI_ALIGN_LEFT, true);
		channel_changed |= ui_item_changed();
		ui_slider(&state->green, "G", 0, 1, true, 100, true, UI_ALIGN_LEFT, true);
		channel_changed |= ui_item_changed();
		ui_slider(&state->blue, "B", 0, 1, true, 100, true, UI_ALIGN_LEFT, true);
		channel_changed |= ui_item_changed();
		if (channel_changed) {
			float hsv[3];
			ui_rgb_to_hsv(state->red, state->green, state->blue, hsv);
			if (hsv[1] > 0)
				state->hue = hsv[0];
			state->sat = hsv[1];
			state->val = hsv[2];
		}
		(*value) = ui_color(round(state->red * 255.0), round(state->green * 255.0), round(state->blue * 255.0), round(a * 255.0));
	}
	else if (pos == 1) {
		ui_slider(&state->hue, "H", 0, 1, true, 100, true, UI_ALIGN_LEFT, true);
		channel_changed |= ui_item_changed();
		ui_slider(&state->sat, "S", 0, 1, true, 100, true, UI_ALIGN_LEFT, true);
		channel_changed |= ui_item_changed();
		ui_slider(&state->val, "V", 0, 1, true, 100, true, UI_ALIGN_LEFT, true);
		channel_changed |= ui_item_changed();
		ui_hsv_to_rgb(state->hue, state->sat, state->val, &state->red);
		(*value) = ui_color(round(state->red * 255.0), round(state->green * 255.0), round(state->blue * 255.0), round(a * 255.0));
	}
	else if (pos == 2) {
		char  tmp[16];
		char *text = tmp;
		sprintf(text, "%x", (*value));
		ui_set_next_id(1);
		char *edited = ui_text_input(&text, "#", UI_ALIGN_LEFT, true, false);
		wheel_changed |= ui_item_changed();
		char hex_code[UI_TEXT_MAX];
		snprintf(hex_code, sizeof(hex_code), "%s", edited);
		if (edited != tmp)
			free(edited);
		if (strlen(hex_code) >= 1 && hex_code[0] == '#') { // Allow # at the beginning
			memmove(hex_code, hex_code + 1, strlen(hex_code));
		}
		if (strlen(hex_code) == 3) { // 3 digit CSS style values like fa0 --> ffaa00
			hex_code[5] = hex_code[2];
			hex_code[4] = hex_code[2];
			hex_code[3] = hex_code[1];
			hex_code[2] = hex_code[1];
			hex_code[1] = hex_code[0];
			hex_code[6] = '\0';
		}
		if (strlen(hex_code) == 4) { // 4 digit CSS style values
			hex_code[7] = hex_code[3];
			hex_code[6] = hex_code[3];
			hex_code[5] = hex_code[2];
			hex_code[4] = hex_code[2];
			hex_code[3] = hex_code[1];
			hex_code[2] = hex_code[1];
			hex_code[1] = hex_code[0];
			hex_code[8] = '\0';
		}
		if (strlen(hex_code) == 6) { // Make the alpha channel optional
			hex_code[7] = hex_code[5];
			hex_code[6] = hex_code[4];
			hex_code[5] = hex_code[3];
			hex_code[4] = hex_code[2];
			hex_code[3] = hex_code[1];
			hex_code[2] = hex_code[0];
			hex_code[0] = 'f';
			hex_code[1] = 'f';
			hex_code[8] = '\0';
		}
#ifdef _WIN32
		(*value) = _strtoi64(hex_code, NULL, 16);
#else
		(*value) = strtol(hex_code, NULL, 16);
#endif
	}
	if (channel_changed) {
		wheel_changed = current->changed = true;
	}

	// Do not close if user clicks
	if (current->input_released && ui_input_in_rect(current->_window_x + px, current->_window_y + py, w, h < 0 ? (current->_y - py) : h) &&
	    current->input_released) {
		current->changed = true;
	}

	ui_pop_id();
	current->item_changed = wheel_changed;
	ui_record_change();
	return (*value);
}

static void scroll_align(ui_t *current, int *line_index) {
	if (current->current_window == NULL)
		return;
	// Scroll down
	if (((*line_index) + 1) * UI_ELEMENT_H() + current->current_window->scroll_offset > current->_h - current->window_header_h) {
		current->current_window->scroll_offset -= UI_ELEMENT_H();
	}
	// Scroll up
	else if (((*line_index) + 1) * UI_ELEMENT_H() + current->current_window->scroll_offset < current->window_header_h) {
		current->current_window->scroll_offset += UI_ELEMENT_H();
	}
}

static char *right_align_number(char *s, int number, int length) {
	sprintf(s, "%d", number);
	while (strlen(s) < length) {
		for (int i = strlen(s) + 1; i > 0; --i) {
			s[i] = s[i - 1];
		}
		s[0] = ' ';
	}
	return s;
}

static bool ui_text_area_is_word_char(char c) {
	return c == '_' || (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

static void ui_text_area_word_bounds(char *text, int pos, int *start, int *end) {
	int   len  = (int)strlen(text);
	*start     = pos;
	*end       = pos;
	if (!(pos < len && ui_text_area_is_word_char(text[pos])) && !(pos > 0 && ui_text_area_is_word_char(text[pos - 1]))) {
		return;
	}
	while (*start > 0 && ui_text_area_is_word_char(text[*start - 1])) {
		(*start)--;
	}
	while (*end < len && ui_text_area_is_word_char(text[*end])) {
		(*end)++;
	}
}

static void ui_text_area_mouse(ui_t *current, char *lines, int line_count, int *line, int *col) {
	int l      = (int)floorf((current->input_y - current->_window_y - current->_y) / UI_ELEMENT_H());
	l          = l < 0 ? 0 : l >= line_count ? line_count - 1 : l;
	char *text = ui_extract_line(lines, l);
	int   len  = (int)strlen(text);
	float x    = current->input_x - (current->_window_x + current->_x + UI_TEXT_OFFSET());
	float w    = 0;
	int   c    = 0;
	while (c < len) {
		float cw = draw_sub_string_width(current->ops->font, current->font_size, text, c, c + 1);
		if (w + cw / 2 > x) {
			break;
		}
		w += cw;
		c++;
	}
	*line = l;
	*col  = c;
}

static void ui_text_area_select(ui_t *current, char *lines, int *line_index) {
	char *line               = ui_extract_line(lines, text_area_caret_line);
	(*line_index)            = text_area_caret_line;
	current->cursor_x        = text_area_caret_col;
	current->cursor_sticky_x = text_area_caret_col;
	if (text_area_anchor_line == text_area_caret_line) {
		text_area_selection_start = -1;
		current->highlight_anchor = text_area_anchor_col;
	}
	else {
		text_area_selection_start     = text_area_anchor_line;
		text_area_selection_start_col = text_area_anchor_col;
		current->highlight_anchor     = text_area_anchor_line < text_area_caret_line ? 0 : (int)strlen(line);
	}
	strcpy(current->text_selected, line);
}

void ui_text_area_clear_selection() {
	text_area_selection_start = -1;
}

// Line where the multi-line selection started, -1 when there is none
int ui_text_area_selection_line() {
	return text_area_selection_start;
}

static void handle_line_select(ui_t *current, int *line_index) {
	if (current->is_shift_down) {
		if (text_area_selection_start == -1) {
			text_area_selection_start     = (*line_index);
			text_area_selection_start_col = current->cursor_x;
		}
		current->highlight_anchor = 0;
	}
	else
		text_area_selection_start = -1;
}

static int ui_word_count(char *str) {
	if (str == NULL || str[0] == '\0') {
		return 0;
	}
	int i     = 0;
	int count = 1;
	while (str[i] != '\0') {
		if (str[i] == ' ' || str[i] == '\n') {
			count++;
		}
		i++;
	}
	return count;
}

static char temp[128];

static char *ui_extract_word(char *str, int word) {
	int pos    = 0;
	int len    = strlen(str);
	int word_i = 0;
	for (int i = 0; i < len; ++i) {
		if (str[i] == ' ' || str[i] == '\n') {
			word_i++;
			continue;
		}
		if (word_i < word) {
			continue;
		}
		if (word_i > word) {
			break;
		}
		if (pos < (int)sizeof(temp) - 1) {
			temp[pos++] = str[i];
		}
	}
	temp[pos] = 0;
	return temp;
}

static int ui_line_pos(char *str, int line) {
	int i            = 0;
	int current_line = 0;
	while (str[i] != '\0' && current_line < line) {
		if (str[i] == '\n' || str[i] == UI_SOFT_BREAK) {
			current_line++;
		}
		i++;
	}
	return i;
}

static char *lines_buffer = NULL;
static int   lines_size   = 0;

// Line and column of a char offset, an offset at a line end stays on that line
static void ui_text_area_line_col(char *lines, int pos, int *line, int *col) {
	int start = 0;
	int i     = 0;
	*line     = 0;
	for (; i < pos && lines[i] != '\0'; ++i) {
		if (lines[i] == '\n' || lines[i] == UI_SOFT_BREAK) {
			(*line)++;
			start = i + 1;
		}
	}
	*col = i - start;
}

// Each paragraph is wrapped on its own, a soft break takes the place of a space so offsets into the text stay the same
void ui_text_area_word_wrap(char *lines, char **value, int *line_index, bool selected) {
	ui_t *current    = ui_get_current();
	float spacew     = draw_string_width(current->ops->font, current->font_size, " ");
	float max_w      = current->_w - 10;
	char *text       = string_copy(lines);
	char  word[UI_TEXT_MAX];
	float line_w = 0.0;
	int   start  = 0;
	for (int i = 0;; ++i) {
		char c = text[i];
		if (c != ' ' && c != UI_SOFT_BREAK && c != '\n' && c != '\0') {
			continue;
		}
		int len = i - start < UI_TEXT_MAX - 1 ? i - start : UI_TEXT_MAX - 1;
		memcpy(word, text + start, len);
		word[len]    = '\0';
		float word_w = draw_string_width(current->ops->font, current->font_size, word);
		if (start > 0 && text[start - 1] != '\n') {
			bool wrap        = line_w > 0 && line_w + spacew + word_w > max_w;
			lines[start - 1] = wrap ? UI_SOFT_BREAK : ' ';
			line_w           = wrap ? 0 : line_w + spacew;
		}
		line_w += word_w;
		if (c == '\n') {
			line_w = 0.0;
		}
		if (c == '\0') {
			break;
		}
		start = i + 1;
	}
	free(text);
	if (selected) {
		int anchor_line;
		ui_text_area_line_col(lines, text_area_wrap_cursor, line_index, &current->cursor_x);
		ui_text_area_line_col(lines, text_area_wrap_anchor, &anchor_line, &current->highlight_anchor);
		(*value) = string_copy(ui_extract_line(lines, (*line_index)));
		strcpy(current->text_selected, (*value));
	}
}

// Narrowest text area the word wrap fits every word in, a word is never split
float ui_text_area_word_wrap_w(char *text) {
	ui_t *current = ui_get_current();
	float w       = 0.0;
	int   count   = ui_word_count(text);
	for (int i = 0; i < count; ++i) {
		float wordw = draw_string_width(current->ops->font, current->font_size, ui_extract_word(text, i));
		if (wordw > w) {
			w = wordw;
		}
	}
	return w + draw_string_width(current->ops->font, current->font_size, " ") + 10;
}

void ui_text_area_draw_line_numbers(int line_count) {
	ui_t       *current   = ui_get_current();
	ui_theme_t *theme     = current->ops->theme;
	float       _y        = current->_y;
	int         _TEXT_COL = theme->TEXT_COL;
	theme->TEXT_COL       = theme->HOVER_COL;
	int  max_length       = ceil(log(line_count + 0.5) / log(10)); // Express log_10 with natural log
	char s[64];
	for (int i = 0; i < line_count; ++i) {
		ui_text(right_align_number(&s[0], i + 1, max_length), UI_ALIGN_LEFT, 0x00000000);
		current->_y -= UI_ELEMENT_OFFSET();
	}
	theme->TEXT_COL = _TEXT_COL;
	current->_y     = _y;

	sprintf(s, "%d", line_count);
	float numbers_w = draw_string_width(current->ops->font, current->font_size, s) + 24 * UI_SCALE();
	current->_x += numbers_w;
	current->_w -= numbers_w - UI_SCROLL_W();
}

static char ui_text_area_lower(char c) {
	return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static int ui_text_area_search_next(char *line, char *search, int from) {
	int len = strlen(search);
	if (len == 0) {
		return -1;
	}
	for (int i = from; line[i] != '\0'; ++i) {
		int j = 0;
		while (j < len && ui_text_area_lower(line[i + j]) == ui_text_area_lower(search[j])) {
			j++;
		}
		if (j == len) {
			return i;
		}
	}
	return -1;
}

static void ui_text_area_draw_search(char *line) {
	// Highlight the occurrences of ui_text_area_search
	if (ui_text_area_search == NULL || ui_text_area_search[0] == '\0') {
		return;
	}
	ui_t *current = ui_get_current();
	if (!ui_is_visible(UI_ELEMENT_H())) {
		return;
	}
	int   len = strlen(ui_text_area_search);
	float off = UI_TEXT_OFFSET();
	float h   = UI_ELEMENT_H() - current->button_offset_y * 3.0;
	int   i   = ui_text_area_search_next(line, ui_text_area_search, 0);
	while (i >= 0) {
		float x = current->_x + off + draw_sub_string_width(current->ops->font, current->font_size, line, 0, i);
		float w = draw_sub_string_width(current->ops->font, current->font_size, line, i, i + len);
		draw_set_color(0x77ffee00);
		draw_filled_rect(x, current->_y + current->button_offset_y * 1.5, w, h);
		i = ui_text_area_search_next(line, ui_text_area_search, i + len);
	}
}

char *ui_text_area(char **value, int *line_index, int align, bool editable, char *label, bool word_wrap) {
	ui_t   *current       = ui_get_current();
	ui_id_t text_id       = current->next_id != 0 ? current->next_id : (ui_id_t)value;
	char   *original_text = (*value);
	current->item_changed = false;
	// Lines are edited in a scratch copy, the text of the caller is left untouched
	char *scratch    = string_replace_all((*value), "\t", "    ");
	(*value)         = scratch;
	ui_id_t widget_id = ui_widget_id(value, UI_ID_TEXT);
	bool    selected  = current->text_selected_id == widget_id;                       // Text being edited
	current->next_id = 0;                                                            // Internal labels must not consume the text areas identity

	// Tighter line spacing
	ui_theme_t *line_theme     = current->ops->theme;
	int         _ELEMENT_H     = line_theme->ELEMENT_H;
	int         _BUTTON_H      = line_theme->BUTTON_H;
	float       _font_offset_y = current->font_offset_y;
	line_theme->ELEMENT_H      = (int)(_ELEMENT_H * 0.85);
	line_theme->BUTTON_H       = _BUTTON_H - (_ELEMENT_H - line_theme->ELEMENT_H);
	current->font_offset_y     = (UI_ELEMENT_H() - draw_font_height(current->ops->font, current->font_size)) / 2.0;

	int text_size = strlen((*value)) + 1 + UI_TEXT_MAX;
	if (lines_size < text_size) {
		if (lines_buffer != NULL) {
			free(lines_buffer);
		}
		lines_buffer = malloc(text_size);
		lines_size   = text_size;
	}

	char *lines = lines_buffer;
	strcpy(lines, (*value));
	bool show_label              = (lines[0] == '\0');
	bool key_pressed             = selected && current->is_key_pressed;
	current->highlight_on_select = false;
	current->tab_switch_enabled  = false;
	if (word_wrap && (*value)[0] != '\0') {
		ui_text_area_word_wrap(lines, value, line_index, selected);
	}
	int line_count = ui_line_count(lines);
	if (ui_text_area_line_numbers) {
		ui_text_area_draw_line_numbers(line_count);
	}
	int  cursor_start_x  = current->cursor_x;
	bool has_selection   = current->cursor_x != current->highlight_anchor; // Backspace and delete remove the selection only, the new line stays
	int  active_line_len = selected ? (int)strlen(ui_extract_line(lines, (*line_index))) : 0;

	ui_theme_t *theme = current->ops->theme;
	float       area_y = current->_y;
	float       area_h = line_count * UI_ELEMENT_H() > ui_text_area_min_h ? line_count * UI_ELEMENT_H() : ui_text_area_min_h;
	draw_set_color(theme->SEPARATOR_COL); // Background
	ui_draw_rect(true, true, current->_x + current->button_offset_y, current->_y + current->button_offset_y, current->_w - current->button_offset_y * 2,
	             area_h - current->button_offset_y * 2);

	ui_text_coloring_t *_text_coloring = current->text_coloring;
	current->text_coloring             = ui_text_area_coloring;

	if (ui_get_hover(area_h)) {
		iron_mouse_set_cursor(IRON_CURSOR_IBEAM);
	}
	if (current->input_started) {
		text_area_selection_start = -1;
	}

	bool mouse_select = false;
	if (current->input_started && ui_get_hover(area_h)) {
		int line, col;
		ui_text_area_mouse(current, lines, line_count, &line, &col);
		double now                = iron_time();
		bool   repeat             = now - text_area_last_click_time < 0.4 && text_area_last_click_line == line;
		text_area_clicks          = repeat && text_area_clicks < 3 ? text_area_clicks + 1 : repeat ? 3 : 1;
		text_area_last_click_time = now;
		text_area_last_click_line = line;
		if (text_area_clicks == 1 && !(selected && current->is_shift_down)) {
			text_area_anchor_line = line;
			text_area_anchor_col  = col;
		}
		text_area_caret_line = line;
		text_area_caret_col  = col;
		if (text_area_clicks == 2) {
			ui_text_area_word_bounds(ui_extract_line(lines, line), col, &text_area_anchor_col, &text_area_caret_col);
		}
		else if (text_area_clicks == 3) { // The paragraph, lines joined by soft breaks
			text_area_anchor_line = line;
			text_area_caret_line  = line;
			while (text_area_anchor_line > 0 && lines[ui_line_pos(lines, text_area_anchor_line) - 1] == UI_SOFT_BREAK) {
				text_area_anchor_line--;
			}
			while (text_area_caret_line < line_count - 1 && lines[ui_line_pos(lines, text_area_caret_line + 1) - 1] == UI_SOFT_BREAK) {
				text_area_caret_line++;
			}
			text_area_anchor_col = 0;
			text_area_caret_col  = (int)strlen(ui_extract_line(lines, text_area_caret_line));
		}
		if (!selected) {
			ui_set_next_id(text_id);
			ui_start_text_edit(value, UI_ALIGN_LEFT);
			current->next_id = 0;
			selected         = true;
		}
		text_area_drag_id     = widget_id;
		mouse_select          = true;
		current->is_scrolling = true; // The drag selects text, like a slider it keeps other actions off
	}
	else if (text_area_drag_id == widget_id) {
		// Releasing the mouse deselects the text, editing goes on with the dragged selection
		if (!current->input_down && current->submit_text_id == widget_id) {
			current->text_selected_id  = widget_id;
			current->submit_text_id    = 0;
			current->text_to_submit[0] = '\0';
			current->is_typing         = true;
			selected                   = true;
		}
		if (text_area_clicks == 1 && current->input_down && (current->input_dx != 0 || current->input_dy != 0)) {
			ui_text_area_mouse(current, lines, line_count, &text_area_caret_line, &text_area_caret_col);
		}
		mouse_select = selected;
		if (!current->input_down) {
			text_area_drag_id = 0;
		}
	}
	if (mouse_select) {
		ui_text_area_select(current, lines, line_index);
		// The word wrap copy only fits the line that was active before
		if ((*value) != scratch) {
			free((*value));
			(*value) = scratch;
		}
	}

	int  lines_off         = 0;
	int  edit_line_pos     = -1;
	int  edit_line_old_len = 0;
	char edit_new_text[UI_TEXT_MAX];
	edit_new_text[0] = '\0';
	for (int i = 0; i < line_count; ++i) { // Draw lines
		char *line = ui_extract_line_off(lines, 0, &lines_off);
		ui_text_area_draw_search(line);
		// Text input
		if ((!selected && ui_get_hover(UI_ELEMENT_H())) || (selected && i == (*line_index))) {
			(*line_index)      = i; // Set active line
			strcpy((*value), line);
			current->submit_text_id = 0;
			// Suppress cut / paste / select-all in ui_update_text_edit for multi-line handling
			bool _is_cut            = ui_is_cut;
			bool _is_copy           = ui_is_copy;
			bool _is_paste          = ui_is_paste;
			bool _is_a_down         = current->is_a_down;
			int  _key_char          = current->key_char;
			int  _key_code          = current->key_code;
			int  _highlight_anchor  = current->highlight_anchor;
			bool _is_key_pressed    = current->is_key_pressed;
			bool paste_is_multiline = ui_is_paste && strchr(ui_text_to_paste, '\n') != NULL;
			if ((text_area_selection_start != -1 && text_area_selection_start != i) || paste_is_multiline) {
				ui_is_cut   = false;
				ui_is_copy  = false;
				ui_is_paste = false;
				// Suppress editing keys for multi-line selection, keep navigation keys active
				if (current->key_code == KEY_CODE_BACKSPACE || current->key_code == KEY_CODE_DELETE || current->key_code == KEY_CODE_RETURN ||
				    current->key_code == KEY_CODE_ESCAPE) {
					current->is_key_pressed = false;
				}
				// Fix highlight for active line: anchor at end-of-line when selection comes from below
				if (text_area_selection_start > i) {
					current->highlight_anchor = (int)strlen(line);
				}
			}
			// When back on the start line during an active shift-selection, restore the original column as anchor
			if (text_area_selection_start == i && current->is_shift_down) {
				current->highlight_anchor = text_area_selection_start_col;
			}
			if (current->is_ctrl_down && current->is_a_down) {
				current->key_char = 0; // Prevent
			}
			ui_set_next_id(text_id);
			ui_text_input(value, show_label ? label : "", align, editable, false);
			if ((text_area_selection_start != -1 && text_area_selection_start != i) || paste_is_multiline) {
				// Restore flags that were suppressed for multi-line handling
				ui_is_cut                 = _is_cut;
				ui_is_copy                = _is_copy;
				ui_is_paste               = _is_paste;
				current->key_code         = _key_code;
				current->highlight_anchor = _highlight_anchor;
				current->is_key_pressed   = _is_key_pressed;
			}
			current->is_a_down = _is_a_down;
			current->key_char  = _key_char;
			if (selected && current->key_code != KEY_CODE_RETURN && current->key_code != KEY_CODE_ESCAPE &&
			    strcmp(line, current->text_selected) != 0) { // Edit text - defer to after loop
				edit_line_pos     = ui_line_pos(lines, i);
				edit_line_old_len = strlen(line);
				strcpy(edit_new_text, current->text_selected);
			}
		}
		// Text
		else {
			if (show_label) {
				int TEXT_COL    = theme->TEXT_COL;
				theme->TEXT_COL = theme->LABEL_COL;
				ui_text(label, UI_ALIGN_RIGHT, 0x00000000);
				theme->TEXT_COL = TEXT_COL;
			}
			else {
				// Multi-line selection highlight
				if (text_area_selection_start > -1 &&
				    ((i >= text_area_selection_start && i < (*line_index)) || (i <= text_area_selection_start && i > (*line_index)))) {
					int   line_height   = UI_ELEMENT_H();
					int   cursor_height = line_height - current->button_offset_y * 3.0;
					float off           = UI_TEXT_OFFSET();
					float hl_x, hl_w;
					if (i == text_area_selection_start && i > (*line_index)) {
						// Start line is below active line: highlight from 0 to start col
						hl_x = current->_x + off;
						hl_w = draw_sub_string_width(current->ops->font, current->font_size, line, 0, text_area_selection_start_col);
					}
					else if (i == text_area_selection_start && i < (*line_index)) {
						// Start line is above active line: highlight from start col to end
						float start_off = draw_sub_string_width(current->ops->font, current->font_size, line, 0, text_area_selection_start_col);
						hl_x            = current->_x + off + start_off;
						hl_w            = draw_string_width(current->ops->font, current->font_size, line) - start_off;
					}
					else {
						// Middle lines: highlight full line
						hl_x = current->_x + off;
						hl_w = draw_string_width(current->ops->font, current->font_size, line);
					}
					if (hl_w > 0) {
						draw_set_color(theme->HOVER_COL + 0x00202020);
						draw_filled_rect(hl_x, current->_y + current->button_offset_y * 1.5, hl_w, cursor_height);
					}
				}
				ui_text(line, align, 0x00000000);
			}
		}
		current->_y -= UI_ELEMENT_OFFSET();
	}
	current->_y += UI_ELEMENT_OFFSET();
	if (current->_y < area_y + area_h + UI_ELEMENT_OFFSET()) {
		current->_y = area_y + area_h + UI_ELEMENT_OFFSET();
	}
	current->text_coloring = _text_coloring;

	if (edit_line_pos >= 0) { // Apply edit after loop to avoid flickering
		ui_remove_chars_at(lines, edit_line_pos, edit_line_old_len);
		ui_insert_chars_at(lines, edit_line_pos, edit_new_text);
	}

	// Multi-line paste with no selection
	bool paste_is_multiline_out = ui_is_paste && strchr(ui_text_to_paste, '\n') != NULL;
	if (selected && paste_is_multiline_out && (text_area_selection_start == -1 || text_area_selection_start == (*line_index))) {
		int pos = ui_line_pos(lines, (*line_index)) + current->cursor_x;
		ui_insert_chars_at(lines, pos, ui_text_to_paste);
		int paste_lines = ui_line_count(ui_text_to_paste) - 1;
		(*line_index) += paste_lines;
		char *last_pasted_line = ui_extract_line(ui_text_to_paste, paste_lines);
		current->cursor_x = current->highlight_anchor = (int)strlen(last_pasted_line);
		text_area_selection_start                     = -1;
		ui_text_to_paste[0]                           = '\0';
		ui_is_paste                                   = false;
		strcpy(current->text_selected, ui_extract_line(lines, (*line_index)));
		(*value) = string_copy(current->text_selected);
	}

	// Multi-line copy/cut/paste
	if (selected && text_area_selection_start != -1 && text_area_selection_start != (*line_index)) {
		// Determine ordered selection bounds
		int sel_top_line, sel_bot_line, sel_top_col, sel_bot_col;
		if (text_area_selection_start < (*line_index)) {
			sel_top_line = text_area_selection_start;
			sel_bot_line = (*line_index);
			sel_top_col  = text_area_selection_start_col;
			sel_bot_col  = current->cursor_x;
		}
		else {
			sel_top_line = (*line_index);
			sel_bot_line = text_area_selection_start;
			sel_top_col  = current->cursor_x;
			sel_bot_col  = text_area_selection_start_col;
		}

		bool copy_truncated = false;
		if (ui_is_copy || ui_is_cut) {
			// Build the selected text spanning multiple lines
			// The copy buffer holds UI_TEXT_MAX chars, the rest of the selection is dropped
			int copied = 0;
			for (int i = sel_top_line; i <= sel_bot_line && !copy_truncated; ++i) {
				char *ln        = ui_extract_line(lines, i);
				int   col_start = (i == sel_top_line) ? sel_top_col : 0;
				int   col_end   = (i == sel_bot_line) ? sel_bot_col : (int)strlen(ln);
				int   len       = col_end - col_start;
				if (len < 0) {
					len = 0;
				}
				if (copied + len + 1 > UI_TEXT_MAX - 1) {
					len            = UI_TEXT_MAX - 1 - copied;
					copy_truncated = true;
				}
				memcpy(ui_text_to_copy + copied, ln + col_start, len);
				copied += len;
				if (i < sel_bot_line && !copy_truncated) {
					ui_text_to_copy[copied++] = lines[ui_line_pos(lines, i + 1) - 1] == UI_SOFT_BREAK ? ' ' : '\n';
				}
			}
			ui_text_to_copy[copied] = '\0';
			iron_copy_to_clipboard(ui_text_to_copy);
			ui_is_copy = false;
		}
		// A cut which did not fit into the copy buffer keeps the text
		if (editable && ((ui_is_cut && !copy_truncated) || current->key_code == KEY_CODE_BACKSPACE || current->key_code == KEY_CODE_DELETE)) {
			// Delete from sel_top_col on sel_top_line to sel_bot_col on sel_bot_line
			int pos_start = ui_line_pos(lines, sel_top_line) + sel_top_col;
			int pos_end   = ui_line_pos(lines, sel_bot_line) + sel_bot_col;
			ui_remove_chars_at(lines, pos_start, pos_end - pos_start);
			(*line_index)     = sel_top_line;
			current->cursor_x = current->highlight_anchor = sel_top_col;
			text_area_selection_start                     = -1;
			strcpy(current->text_selected, ui_extract_line(lines, (*line_index)));
			(*value) = string_copy(current->text_selected);
		}
		if (editable && ui_is_paste) {
			// Delete selected range then insert clipboard
			int pos_start = ui_line_pos(lines, sel_top_line) + sel_top_col;
			int pos_end   = ui_line_pos(lines, sel_bot_line) + sel_bot_col;
			ui_remove_chars_at(lines, pos_start, pos_end - pos_start);
			ui_insert_chars_at(lines, pos_start, ui_text_to_paste);
			// Reposition cursor: count newlines in pasted text
			int paste_lines        = ui_line_count(ui_text_to_paste) - 1;
			(*line_index)          = sel_top_line + paste_lines;
			char *last_pasted_line = ui_extract_line(ui_text_to_paste, paste_lines);
			current->cursor_x = current->highlight_anchor = sel_top_col + (int)strlen(last_pasted_line);
			text_area_selection_start                     = -1;
			ui_text_to_paste[0]                           = '\0';
			ui_is_paste                                   = false;
			strcpy(current->text_selected, ui_extract_line(lines, (*line_index)));
			(*value) = string_copy(current->text_selected);
		}
	}

	if (ui_text_area_scroll_past_end) {
		current->_y += current->_h - current->window_header_h - UI_ELEMENT_H() - UI_ELEMENT_OFFSET();
	}

	if (key_pressed) {
		// Move cursor vertically
		if (current->key_code == KEY_CODE_DOWN && (*line_index) < line_count - 1) {
			handle_line_select(current, line_index);
			current->cursor_sticky_x = current->cursor_sticky_x > current->cursor_x ? current->cursor_sticky_x : current->cursor_x;
			(*line_index)++;
			int next_len      = (int)strlen(ui_extract_line(lines, (*line_index)));
			current->cursor_x = current->cursor_sticky_x < next_len ? current->cursor_sticky_x : next_len;
			if (!current->is_shift_down) {
				current->highlight_anchor = current->cursor_x;
			}
			scroll_align(current, line_index);
		}
		else if (current->key_code == KEY_CODE_UP && (*line_index) > 0) {
			handle_line_select(current, line_index);
			current->cursor_sticky_x = current->cursor_sticky_x > current->cursor_x ? current->cursor_sticky_x : current->cursor_x;
			(*line_index)--;
			int prev_len      = (int)strlen(ui_extract_line(lines, (*line_index)));
			current->cursor_x = current->cursor_sticky_x < prev_len ? current->cursor_sticky_x : prev_len;
			if (!current->is_shift_down) {
				current->highlight_anchor = current->cursor_x;
			}
			scroll_align(current, line_index);
		}
		else if (current->key_code == KEY_CODE_RIGHT && cursor_start_x == active_line_len && (*line_index) < line_count - 1 && !current->is_ctrl_down) {
			handle_line_select(current, line_index);
			(*line_index)++;
			current->cursor_x         = 0;
			current->highlight_anchor = 0;
			current->cursor_sticky_x  = 0;
			strcpy(current->text_selected, ui_extract_line(lines, (*line_index)));
			(*value) = string_copy(current->text_selected);
			scroll_align(current, line_index);
		}
		else if (current->key_code == KEY_CODE_LEFT && cursor_start_x == 0 && (*line_index) > 0 && !current->is_ctrl_down) {
			handle_line_select(current, line_index);
			(*line_index)--;
			int prev_len              = (int)strlen(ui_extract_line(lines, (*line_index)));
			current->cursor_x         = prev_len;
			current->highlight_anchor = prev_len;
			current->cursor_sticky_x  = prev_len;
			strcpy(current->text_selected, ui_extract_line(lines, (*line_index)));
			(*value) = string_copy(current->text_selected);
			scroll_align(current, line_index);
		}
		else if (current->key_code == KEY_CODE_HOME || current->key_code == KEY_CODE_END) {
			text_area_selection_start = -1; // Home/End are single-line operations, cancel multi-line selection
		}
		else if (current->is_ctrl_down && current->is_a_down) { // Select all lines
			// The selection ends at the last line which still fits into the copy buffer
			int last_line = 0;
			int last_len  = 0;
			int size      = 0;
			int off       = 0;
			for (int i = 0; i < line_count; ++i) {
				int len = (int)strlen(ui_extract_line_off(lines, 0, &off));
				if (i > 0 && size + len > UI_TEXT_MAX - 1) {
					break;
				}
				last_line = i;
				last_len  = len;
				size += len + 1;
			}
			text_area_selection_start     = 0;
			text_area_selection_start_col = 0;
			(*line_index)                 = last_line;
			current->highlight_anchor     = 0;
			current->cursor_x             = last_len;
			current->cursor_sticky_x      = current->cursor_x;
			strcpy(current->text_selected, ui_extract_line(lines, (*line_index)));
			(*value) = string_copy(current->text_selected);
			scroll_align(current, line_index);
		}
		else {
			current->cursor_sticky_x = current->cursor_x; // Reset sticky column on any non-vertical move
			if (!current->is_shift_down && !current->is_ctrl_down) {
				text_area_selection_start = -1; // Cancel multi-line selection on non-shift, non-ctrl key
			}
		}
		// New line
		if (editable && current->key_code == KEY_CODE_RETURN && (!word_wrap || ui_text_area_wrap_line_breaks)) {
			(*line_index)++;
			ui_insert_char_at(lines, ui_line_pos(lines, (*line_index) - 1) + current->cursor_x, '\n');
			// Auto indent
			char *prev_line = ui_extract_line(lines, (*line_index) - 1);
			int   indent    = 0;
			while (!word_wrap && prev_line[indent] == ' ') {
				indent++;
			}
			int new_line_pos = ui_line_pos(lines, (*line_index));
			for (int s = 0; s < indent; ++s) {
				ui_insert_char_at(lines, new_line_pos, ' ');
			}
			ui_set_next_id(text_id);
			ui_start_text_edit(value, UI_ALIGN_LEFT);
			current->next_id  = 0;
			current->cursor_x = current->highlight_anchor = indent;
			scroll_align(current, line_index);
		}
		// Delete line
		if (editable && current->key_code == KEY_CODE_BACKSPACE && cursor_start_x == 0 && !has_selection && (*line_index) > 0 &&
		    text_area_selection_start == -1) {
			(*line_index)--;
			current->cursor_x = current->highlight_anchor = strlen(ui_extract_line(lines, (*line_index)));
			ui_remove_chars_at(lines, ui_line_pos(lines, (*line_index) + 1) - 1, 1); // Remove '\n' of the previous line
			scroll_align(current, line_index);
		}
		// Delete line
		if (editable && current->key_code == KEY_CODE_DELETE && (*line_index) < line_count - 1 && cursor_start_x == active_line_len && !has_selection &&
		    text_area_selection_start == -1) {
			current->highlight_anchor = current->cursor_x;
			ui_remove_chars_at(lines, ui_line_pos(lines, (*line_index) + 1) - 1, 1); // Remove '\n' at end of current line
		}
		// Tab indent
		if (editable && current->key_code == KEY_CODE_TAB) {
			int pos = ui_line_pos(lines, (*line_index)) + current->cursor_x;
			ui_insert_chars_at(lines, pos, "    ");
			current->cursor_x += 4;
			current->highlight_anchor = current->cursor_x;
			current->cursor_sticky_x  = current->cursor_x;
		}
		strcpy(current->text_selected, ui_extract_line(lines, (*line_index)));
	}

	if (word_wrap) {
		if (current->text_selected_id == widget_id) {
			text_area_wrap_cursor = ui_line_pos(lines, (*line_index)) + current->cursor_x;
			text_area_wrap_anchor = ui_line_pos(lines, (*line_index)) + current->highlight_anchor;
		}
		// The text handed back has spaces where the wrap broke lines
		for (char *c = lines; *c != '\0'; ++c) {
			if (*c == UI_SOFT_BREAK) {
				*c = ' ';
			}
		}
	}

	line_theme->ELEMENT_H        = _ELEMENT_H;
	line_theme->BUTTON_H         = _BUTTON_H;
	current->font_offset_y       = _font_offset_y;
	current->highlight_on_select = true;
	current->tab_switch_enabled  = true;
	if ((*value) != scratch) { // Line copy made while editing
		free((*value));
	}
	free(scratch);
	// Unchanged text is handed back as it is, a new string is made for an edit only
	current->item_changed = strcmp(original_text, lines) != 0;
	(*value)              = current->item_changed ? string_copy(lines) : original_text;
	ui_record_change();
	return (*value);
}

float UI_MENUBAR_H() {
	ui_t *current = ui_get_current();
	return UI_BUTTON_H() * 1.1 + 2.0 + current->button_offset_y;
}

void ui_begin_menu() {
	ui_t       *current   = ui_get_current();
	ui_theme_t *theme     = current->ops->theme;
	_ELEMENT_OFFSET       = theme->ELEMENT_OFFSET;
	_BUTTON_COL           = theme->BUTTON_COL;
	_SHADOWS              = theme->SHADOWS;
	theme->ELEMENT_OFFSET = 0;
	theme->BUTTON_COL     = theme->SEPARATOR_COL;
	theme->SHADOWS        = false;
	draw_set_color(theme->SEPARATOR_COL);
	draw_filled_rect(0, 0, current->_window_w, UI_MENUBAR_H());
}

void ui_end_menu() {
	ui_theme_t *theme     = ui_get_current()->ops->theme;
	theme->ELEMENT_OFFSET = _ELEMENT_OFFSET;
	theme->BUTTON_COL     = _BUTTON_COL;
	theme->SHADOWS        = _SHADOWS;
}

bool ui_menubar_button(char *text) {
	ui_t *current = ui_get_current();
	current->_w   = draw_string_width(current->ops->font, current->font_size, text) + 25.0 * UI_SCALE();
	return ui_button(text, UI_ALIGN_CENTER, "");
}

const char *ui_theme_keys[] = {"WINDOW_BG_COL", "HOVER_COL",         "BUTTON_COL", "PRESSED_COL",   "TEXT_COL",       "LABEL_COL",  "SEPARATOR_COL",
                               "HIGHLIGHT_COL", "FONT_SIZE",         "ELEMENT_W",  "ELEMENT_H",     "ELEMENT_OFFSET", "ARROW_SIZE", "BUTTON_H",
                               "CHECK_SIZE",    "CHECK_SELECT_SIZE", "SCROLL_W",   "SCROLL_MINI_W", "TEXT_OFFSET",    "TAB_W",      "FILL_BUTTON_BG",
                               "FULL_TABS",     "SHADOWS",           "LINK_STYLE", "VIEWPORT_COL"};

int ui_theme_keys_count = sizeof(ui_theme_keys) / sizeof(ui_theme_keys[0]);

////

f32 ui_MENUBAR_H(ui_t *ui) {
	f32 button_offset_y = (ui->ops->theme->ELEMENT_H * UI_SCALE() - ui->ops->theme->BUTTON_H * UI_SCALE()) / (float)2;
	return ui->ops->theme->BUTTON_H * UI_SCALE() * 1.1 + 2 + button_offset_y;
}

ui_t *ui_create(ui_options_t *ops) {
	ui_t *raw = calloc(1, sizeof(ui_t));
	ui_init(raw, ops);
	return raw;
}

ui_theme_t *ui_theme_create() {
	ui_theme_t *raw = calloc(1, sizeof(ui_theme_t));
	ui_theme_default(raw);
	return raw;
}

void ui_set_font(ui_t *ui, draw_font_t *font) {
	draw_font_init(font);
	ui->ops->font = font;
}
