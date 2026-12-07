
#include "../global.h"

static bool        backdrop_node_sorting = false;
static i32_array_t backdrop_node_dragged = {0};
static i32_array_t backdrop_node_owner   = {0};
static i32_array_t backdrop_node_held    = {0}; // Nodes inside each owner backdrop when the drag started

static bool backdrop_node_selected(ui_nodes_t *nodes, ui_node_t *node) {
	return i32_array_index_of(nodes->nodes_selected_id, node->id) > -1;
}

// Backdrops go first in the canvas so they are drawn behind the other nodes
static void backdrop_node_sort(void *_) {
	backdrop_node_sorting   = false;
	ui_node_t_array_t *list = ui_nodes_get_canvas(true)->nodes;
	i32                at   = 0;
	for (i32 i = 0; i < list->length; ++i) {
		ui_node_t *n = list->buffer[i];
		if (string_equals(n->type, "BACKDROP")) {
			for (i32 j = i; j > at; --j) {
				list->buffer[j] = list->buffer[j - 1];
			}
			list->buffer[at++] = n;
		}
	}
	ui_nodes_hwnd->redraws = 2;
}

static bool backdrop_node_contains(ui_node_canvas_t *canvas, ui_node_t *backdrop, f32 x, f32 y, ui_node_t *n) {
	f32 s = UI_NODES_SCALE();
	return n->x >= x && n->y >= y && n->x + UI_NODE_W(n) / s <= x + UI_NODE_W(backdrop) / s &&
	       n->y + UI_NODE_H(canvas, n) / s <= y + UI_NODE_H(canvas, backdrop) / s;
}

static void backdrop_node_draw_links(ui_node_canvas_t *canvas, ui_nodes_t *nodes) {
	f32 wx = g_ui->_window_x;
	f32 wy = g_ui->_window_y;
	for (i32 i = 0; i < canvas->links->length; ++i) {
		ui_node_link_t *l    = canvas->links->buffer[i];
		ui_node_t      *from = ui_get_node(canvas->nodes, l->from_id);
		ui_node_t      *to   = ui_get_node(canvas->nodes, l->to_id);
		f32             fx   = from == NULL ? g_ui->input_x - wx : UI_NODE_X(from) + UI_NODE_W(from);
		f32             fy   = from == NULL ? g_ui->input_y - wy : UI_NODE_Y(from) + UI_OUTPUT_Y(from, l->from_socket);
		f32             tx   = to == NULL ? g_ui->input_x - wx : UI_NODE_X(to);
		f32             ty   = to == NULL ? g_ui->input_y - wy : UI_NODE_Y(to) + UI_INPUT_Y(canvas, to, l->to_socket) + UI_OUTPUTS_H(to, -1) + UI_BUTTONS_H(to);
		if (nodes->link_drag_id == l->id && nodes->snap_from_id != -1) {
			fx = nodes->snap_x - wx;
			fy = nodes->snap_y - wy;
		}
		if (nodes->link_drag_id == l->id && nodes->snap_to_id != -1) {
			tx = nodes->snap_x - wx;
			ty = nodes->snap_y - wy;
		}
		bool highlight = i32_array_index_of(nodes->nodes_selected_id, l->from_id) > -1 || i32_array_index_of(nodes->nodes_selected_id, l->to_id) > -1;
		ui_draw_link(fx, fy, tx, ty, highlight);
	}
}

static void backdrop_node_draw_canvas(ui_node_canvas_t *canvas, ui_nodes_t *nodes, f32 x, f32 y, f32 w, f32 h) {
	f32 top = g_ui->scissor ? g_ui->window_header_h : 0;
	if (y < top) {
		h -= top - y;
		y = top;
	}
	if (w <= 0 || h <= 0) {
		return;
	}
	draw_scissor(x, y, w, h);
	ui_nodes_draw_canvas_grid();
	backdrop_node_draw_links(canvas, nodes);
	ui_nodes_on_draw_links(canvas);
}

// The body hides the grid and links drawn before the nodes, draw them again under a tint
static void backdrop_node_draw_body(ui_node_canvas_t *canvas, ui_nodes_t *nodes, ui_node_t *node, f32 x, f32 y, f32 w, f32 h) {
	// The rounded bottom corners keep the body color, the grid would cover the outline there
	i32 r = g_ui->filled_round_corner_image.width;
	backdrop_node_draw_canvas(canvas, nodes, x, y, w, h - r);
	backdrop_node_draw_canvas(canvas, nodes, x + r, y + h - r, w - r * 2, r);
	if (g_ui->scissor) {
		draw_scissor(0, g_ui->window_header_h, g_ui->_window_w, g_ui->_window_h - g_ui->window_header_h);
	}
	else {
		draw_flush();
		gpu_disable_scissor();
	}
	draw_set_color((node->color & 0x00ffffff) | 0x30000000);
	ui_nodes_fill_rounded_bottom(x, y, w, h);
}

void backdrop_node_button(i32 node_id) {
	ui_node_canvas_t *canvas = ui_nodes_get_canvas(true);
	ui_nodes_t       *nodes  = ui_nodes_get_nodes();
	ui_node_t        *node   = ui_get_node(canvas->nodes, node_id);
	ui_node_button_t *body   = node->buttons->buffer[0];
	ui_nodes_style_update(node);

	if (nodes->move_on_top == node) {
		nodes->move_on_top = NULL;
	}
	for (i32 i = 0; !backdrop_node_sorting && canvas->nodes->buffer[i] != node; ++i) {
		if (!string_equals(canvas->nodes->buffer[i]->type, "BACKDROP")) {
			backdrop_node_sorting = true;
			sys_notify_on_next_frame(&backdrop_node_sort, NULL);
		}
	}

	// The base already moved the selected backdrop this frame, the nodes it held when the drag started move along
	bool dragging = nodes->nodes_drag && backdrop_node_selected(nodes, node) && !g_ui->input_down_r;
	f32  dx       = g_ui->input_dx / UI_NODES_SCALE();
	f32  dy       = g_ui->input_dy / UI_NODES_SCALE();
	if (dragging && i32_array_index_of(&backdrop_node_dragged, node->id) == -1) {
		i32_array_push(&backdrop_node_dragged, node->id);
		for (i32 i = 0; i < canvas->nodes->length; ++i) {
			ui_node_t *n = canvas->nodes->buffer[i];
			if (n != node && !backdrop_node_selected(nodes, n) && backdrop_node_contains(canvas, node, node->x - dx, node->y - dy, n)) {
				i32_array_push(&backdrop_node_owner, node->id);
				i32_array_push(&backdrop_node_held, n->id);
			}
		}
	}
	else if (!nodes->nodes_drag) {
		backdrop_node_dragged.length = 0;
		backdrop_node_owner.length   = 0;
		backdrop_node_held.length    = 0;
	}
	if (dragging && (dx != 0 || dy != 0)) {
		for (i32 i = 0; i < backdrop_node_held.length; ++i) {
			ui_node_t *n = backdrop_node_owner.buffer[i] == node->id ? ui_get_node(canvas->nodes, backdrop_node_held.buffer[i]) : NULL;
			if (n != NULL && !backdrop_node_selected(nodes, n)) {
				n->x += dx;
				n->y += dy;
			}
		}
	}

	f32 x      = (int)UI_NODE_X(node);
	f32 y      = ui_nodes_header_bottom(node);
	f32 w      = (int)UI_NODE_W(node);
	f32 bottom = (int)UI_NODE_Y(node) + (int)UI_NODE_H(canvas, node);
	backdrop_node_draw_body(canvas, nodes, node, x, y, w, bottom - y);
	ui_nodes_resize(node, &body->height, 140, 3);
}

void backdrop_node_init() {

	ui_node_t *backdrop_node_def = ui_node_create(
	    (ui_node_t){.id      = 0,
	                .name    = _tr("Backdrop"),
	                .type    = "BACKDROP",
	                .x       = 0,
	                .y       = 0,
	                .color   = 0xff62676d,
	                .inputs  = any_array_create_from_raw((void *[]){}, 0),
	                .outputs = any_array_create_from_raw((void *[]){}, 0),
	                .buttons = any_array_create_from_raw(
	                    (void *[]){
	                        ui_node_button_create((ui_node_button_t){.name          = "backdrop_node_button",
	                                                                 .type          = "CUSTOM",
	                                                                 .output        = -1,
	                                                                 .default_value = f32_array_create_x(0),
	                                                                 .data          = NULL,
	                                                                 .min           = 0.0,
	                                                                 .max           = 1.0,
	                                                                 .precision     = 100,
	                                                                 .height        = 10}),
	                    },
	                    1),
	                .width = 400,
	                .flags = 0});

	any_array_push(nodes_material_utilities, backdrop_node_def);
	any_map_set(ui_nodes_custom_buttons, "backdrop_node_button", backdrop_node_button);
	any_map_set(ui_nodes_context_menus, "BACKDROP", ui_nodes_style_menu);
}
