
#include "../global.h"

void sticky_note_node_button(i32 node_id) {
	ui_node_canvas_t *canvas = ui_nodes_get_canvas(true);
	ui_node_t        *node   = ui_get_node(canvas->nodes, node_id);
	ui_node_button_t *but    = node->buttons->buffer[0];
	char             *text   = but->data != NULL ? (char *)but->data->buffer : "";
	f32              *size   = &but->default_value->buffer[0];
	f32               y      = g_ui->_y;
	f32               top    = ui_nodes_header_bottom(node);
	ui_nodes_style_update(node);

	draw_set_color((node->color & 0x00ffffff) | 0x40000000);
	ui_nodes_fill_rounded_bottom((int)UI_NODE_X(node), top, (int)UI_NODE_W(node), (int)UI_NODE_Y(node) + (int)UI_NODE_H(canvas, node) - top);

	// The size grows with the text, resizing starts from what is shown
	f32  shown   = but->height + (y - top) / UI_LINE_H();
	f32  from    = shown;
	f32 *width   = &but->default_value->buffer[1];
	f32  from_w  = node->width;
	f32  min_w   = math_max(140, ui_text_area_word_wrap_w(text) / UI_NODES_SCALE());
	bool on_edge = ui_nodes_resize(node, &shown, min_w, 2);
	if (shown != from) {
		*size = shown;
	}
	// Words too long to wrap widen the note, the width set by the user returns once they are gone
	if (*width == 0 || node->width != from_w) {
		*width = node->width;
	}
	if (node->width != math_max(*width, min_w)) {
		node->width            = math_max(*width, min_w);
		ui_nodes_hwnd->redraws = 2;
	}

	ui_theme_t *theme             = g_ui->ops->theme;
	i32         sep_col           = theme->SEPARATOR_COL;
	i32         but_col           = theme->BUTTON_COL;
	i32         hover             = theme->HOVER_COL;
	theme->SEPARATOR_COL          = 0x00000000;
	theme->BUTTON_COL             = 0x00000000;
	theme->HOVER_COL              = (hover & 0x00ffffff) | 0xb0000000;
	ui_text_area_min_h            = (*size < 2 ? 2 : *size) * UI_LINE_H() - UI_ELEMENT_OFFSET();
	ui_text_input_box             = false;
	ui_text_area_wrap_line_breaks = true;
	bool input_enabled            = g_ui->input_enabled;
	g_ui->input_enabled           = input_enabled && !on_edge;
	g_ui->_y                      = top;
	ui_set_next_id((ui_id_t)&but->data);
	ui_text_area(&text, &ui_nodes_editor_state(node)->line, UI_ALIGN_LEFT, true, "", true);
	if (ui_item_changed()) {
		but->data = u8_array_create_from_string(text);
	}
	g_ui->input_enabled           = input_enabled;
	ui_text_area_min_h            = 0.0;
	ui_text_input_box             = true;
	ui_text_area_wrap_line_breaks = false;
	theme->SEPARATOR_COL          = sep_col;
	theme->BUTTON_COL             = but_col;
	theme->HOVER_COL              = hover;

	f32 height = (g_ui->_y - y) / UI_LINE_H();
	if (but->height != height) {
		but->height            = height;
		ui_nodes_hwnd->redraws = 2;
	}
}

void sticky_note_node_init() {

	ui_node_t *sticky_note_node_def = ui_node_create(
	    (ui_node_t){.id      = 0,
	                .name    = _tr("Sticky Note"),
	                .type    = "STICKY_NOTE",
	                .x       = 0,
	                .y       = 0,
	                .color   = 0xffe0c050,
	                .inputs  = any_array_create_from_raw((void *[]){}, 0),
	                .outputs = any_array_create_from_raw((void *[]){}, 0),
	                .buttons = any_array_create_from_raw(
	                    (void *[]){
	                        ui_node_button_create((ui_node_button_t){.name          = "sticky_note_node_button",
	                                                                 .type          = "CUSTOM",
	                                                                 .output        = -1,
	                                                                 .default_value = f32_array_create_x(3),
	                                                                 .data          = NULL,
	                                                                 .min           = 0.0,
	                                                                 .max           = 1.0,
	                                                                 .precision     = 100,
	                                                                 .height        = 3}),
	                    },
	                    1),
	                .width = 180,
	                .flags = 0});

	any_array_push(nodes_material_utilities, sticky_note_node_def);
	any_map_set(ui_nodes_custom_buttons, "sticky_note_node_button", sticky_note_node_button);
	any_map_set(ui_nodes_context_menus, "STICKY_NOTE", ui_nodes_style_menu);
}
