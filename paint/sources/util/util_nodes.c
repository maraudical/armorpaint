
#include "../global.h"

void ui_nodes_get_linked_nodes(ui_node_t_array_t *linked_nodes, ui_node_t *n, ui_node_canvas_t *c) {
	if (array_index_of(linked_nodes, n) == -1 && (n->flags & UI_NODE_FLAG_PREVIEW)) {
		any_array_push(linked_nodes, n);
	}
	for (i32 i = 0; i < c->links->length; ++i) {
		ui_node_link_t *l = c->links->buffer[i];
		if (l->from_id == n->id) {
			ui_node_t *nn = ui_get_node(c->nodes, l->to_id);
			if (nn != NULL) {
				ui_nodes_get_linked_nodes(linked_nodes, nn, c);
			}
		}
	}
}

node_group_t_array_t *ui_nodes_groups() {
	return ui_nodes_canvas_type == CANVAS_TYPE_MESH ? g_project->_->mesh_groups : g_project->_->material_groups;
}

node_group_t *ui_nodes_find_group(char *group_name) {
	return ui_nodes_canvas_type == CANVAS_TYPE_MESH ? nodes_mesh_get_group(group_name) : project_get_material_group_by_name(group_name);
}

bool ui_nodes_group_in_use(node_group_t *group) {
	return ui_nodes_canvas_type == CANVAS_TYPE_MESH ? nodes_mesh_group_in_use(group) : project_is_material_group_in_use(group);
}

bool ui_nodes_contains_node_group_recursive(node_group_t *group, char *group_name) {
	if (group == NULL) {
		return false;
	}
	if (string_equals(group->canvas->name, group_name)) {
		return true;
	}
	for (i32 i = 0; i < group->canvas->nodes->length; ++i) {
		ui_node_t *n = group->canvas->nodes->buffer[i];
		if (string_equals(n->type, "GROUP")) {
			node_group_t *g = ui_nodes_find_group(n->name);
			if (g != NULL && ui_nodes_contains_node_group_recursive(g, group_name)) {
				return true;
			}
		}
	}
	return false;
}

bool ui_nodes_can_place_group(char *group_name) {
	// Prevent Recursive node groups
	// The group to place must not contain the current group or a group that contains the current group
	if (ui_nodes_group_stack->length > 0) {
		for (i32 i = 0; i < ui_nodes_group_stack->length; ++i) {
			node_group_t *g = ui_nodes_group_stack->buffer[i];
			if (ui_nodes_contains_node_group_recursive(ui_nodes_find_group(group_name), g->canvas->name))
				return false;
		}
	}
	// Group was deleted / renamed
	return ui_nodes_find_group(group_name) != NULL;
}

static ui_node_t_array_t *ui_nodes_group_parents() {
	ui_node_t_array_t *parents = any_array_create_from_raw((void *[]){}, 0);
	ui_node_canvas_t  *outer   = ui_nodes_get_canvas(false);
	for (i32 i = 0; i < ui_nodes_group_stack->length; ++i) {
		char      *gname      = ui_nodes_group_stack->buffer[i]->canvas->name;
		ui_node_t *group_node = NULL;
		for (i32 j = 0; j < outer->nodes->length; ++j) {
			ui_node_t *n = outer->nodes->buffer[j];
			if (string_equals(n->type, "GROUP") && string_equals(n->name, gname)) {
				group_node = n;
				break;
			}
		}
		if (group_node != NULL) {
			any_array_push(parents, group_node);
		}
		outer = ui_nodes_group_stack->buffer[i]->canvas;
	}
	return parents;
}

gpu_texture_t *ui_nodes_get_node_preview_image(ui_node_t *n) {
	if (n == NULL) {
		return NULL;
	}
	gpu_texture_t *img = NULL;
	if (string_equals(n->type, "LAYER") || string_equals(n->type, "LAYER_MASK")) {
		i32 id = n->buttons->buffer[0]->default_value->buffer[0];
		if (id < g_project->_->layers->length) {
			img = g_project->_->layers->buffer[id]->texpaint;
		}
	}
	else if (string_equals(n->type, "PAINT")) {
		slot_layer_t *l = paint_node_layer(n);
		img             = l != NULL ? l->texpaint : NULL;
	}
	else if (string_equals(n->type, "MATERIAL")) {
		i32 id = n->buttons->buffer[0]->default_value->buffer[0];
		if (id < g_project->_->materials->length) {
			img = g_project->_->materials->buffer[id]->image;
		}
	}
	else if (string_equals(n->type, "OUTPUT_MATERIAL_PBR")) {
		img = g_context->material->image;
	}
	else if (string_equals(n->type, "brush_output_node")) {
		img = g_context->brush->image;
	}
	else if (string_equals(n->type, "TEX_IMAGE") &&
	         (n->inputs->length == 0 || ui_nodes_canvas_type == CANVAS_TYPE_MESH || parser_material_get_input_link(n->inputs->buffer[0]) == NULL)) {
		i32 i = n->buttons->buffer[0]->default_value->buffer[0];
		if (i >= 0 && i < g_project->_->assets->length) { // 9999 - Texture deleted
			img = project_get_image(g_project->_->assets->buffer[i]);
		}
	}
	else if (string_equals(n->type, "TEX_BAKE")) {
		char            *rt_name = string("bake_texture_node_%d", n->id);
		render_target_t *rt      = any_map_get(render_path_render_targets, rt_name);
		if (rt != NULL) {
			img = rt->_image;
		}
	}
	else if (string_equals(n->type, "TEX_SKY") && ui_nodes_canvas_type == CANVAS_TYPE_MATERIAL) {
		i32 socket = i32_imap_get(g_context->node_preview_socket_map, n->id);
		if (socket <= 0 && nodes_mesh_link(ui_nodes_get_canvas(true), n, 0) == NULL) {
			ui_node_t_array_t *parents = ui_nodes_group_parents();
			img                        = sky_texture_node_preview_image(n, parents);
			array_free(parents);
			free(parents);
		}
		else {
			img = any_imap_get(g_context->node_preview_map, n->id);
		}
	}
	else if (starts_with(n->type, "NEURAL_") && n->outputs->length > 0) {
		i32 socket = i32_imap_get(g_context->node_preview_socket_map, n->id);
		if (socket < 0 || socket >= n->outputs->length) {
			socket = 0;
		}
		img = any_imap_get(neural_node_results, n->outputs->buffer[socket]->id);
	}
	else if (ui_nodes_canvas_type == CANVAS_TYPE_MATERIAL) {
		img = any_imap_get(g_context->node_preview_map, n->id);
	}
	return img;
}

bool ui_nodes_has_group(ui_node_canvas_t *c) {
	for (i32 i = 0; i < c->nodes->length; ++i) {
		ui_node_t *n = c->nodes->buffer[i];
		if (string_equals(n->type, "GROUP")) {
			return true;
		}
	}
	return false;
}

ui_node_canvas_t *ui_nodes_get_group(ui_node_canvas_t_array_t *canvases, char *name) {
	for (i32 i = 0; i < canvases->length; ++i) {
		ui_node_canvas_t *c = canvases->buffer[i];
		if (string_equals(c->name, name)) {
			return c;
		}
	}
	return NULL;
}

void ui_nodes_traverse_group(ui_node_canvas_t_array_t *mgroups, ui_node_canvas_t *c) {
	for (i32 i = 0; i < c->nodes->length; ++i) {
		ui_node_t *n = c->nodes->buffer[i];
		if (string_equals(n->type, "GROUP")) {
			if (ui_nodes_get_group(mgroups, n->name) == NULL) {
				ui_node_canvas_t_array_t *canvases = any_array_create_from_raw((void *[]){}, 0);
				for (i32 i = 0; i < g_project->_->material_groups->length; ++i) {
					node_group_t *g = g_project->_->material_groups->buffer[i];
					any_array_push(canvases, g->canvas);
				}
				ui_node_canvas_t *group = ui_nodes_get_group(canvases, n->name);
				any_array_push(mgroups, util_clone_canvas(group));
				ui_nodes_traverse_group(mgroups, group);
			}
		}
	}
}

i32 ui_nodes_get_node_x() {
	return math_floor((mouse_x - ui_nodes_wx - UI_NODES_PAN_X()) / (float)UI_NODES_SCALE());
}

i32 ui_nodes_get_node_y() {
	return math_floor((mouse_y - ui_nodes_wy - UI_NODES_PAN_Y()) / (float)UI_NODES_SCALE());
}

node_list_t_array_t *ui_nodes_get_node_list() {
	return ui_nodes_canvas_type == CANVAS_TYPE_MATERIAL ? nodes_material_list : ui_nodes_canvas_type == CANVAS_TYPE_MESH ? nodes_mesh_list : nodes_brush_list;
}

string_array_t *ui_nodes_get_categories() {
	return ui_nodes_canvas_type == CANVAS_TYPE_MATERIAL ? nodes_material_categories
	       : ui_nodes_canvas_type == CANVAS_TYPE_MESH   ? nodes_mesh_categories
	                                                    : nodes_brush_categories;
}

ui_node_canvas_t *ui_nodes_get_canvas(bool groups) {
	if (ui_nodes_canvas_type == CANVAS_TYPE_MESH) {
		if (groups && ui_nodes_group_stack->length > 0) {
			return ui_nodes_group_stack->buffer[ui_nodes_group_stack->length - 1]->canvas;
		}
		return nodes_mesh_get(g_context->paint_object, true)->canvas;
	}
	if (ui_nodes_canvas_type == CANVAS_TYPE_MATERIAL) {
		if (groups && ui_nodes_group_stack->length > 0) {
			return ui_nodes_group_stack->buffer[ui_nodes_group_stack->length - 1]->canvas;
		}
		else {
			return g_context->material->canvas;
		}
	}
	else {
		return g_context->brush->canvas;
	}
}

ui_nodes_t *ui_nodes_get_nodes() {
	if (ui_nodes_canvas_type == CANVAS_TYPE_MESH) {
		if (ui_nodes_group_stack->length > 0) {
			return ui_nodes_group_stack->buffer[ui_nodes_group_stack->length - 1]->nodes;
		}
		return nodes_mesh_get(g_context->paint_object, true)->nodes;
	}
	if (ui_nodes_canvas_type == CANVAS_TYPE_MATERIAL) {
		if (ui_nodes_group_stack->length > 0) {
			return ui_nodes_group_stack->buffer[ui_nodes_group_stack->length - 1]->nodes;
		}
		else {
			return g_context->material->nodes;
		}
	}
	else {
		return g_context->brush->nodes;
	}
}

void ui_nodes_canvas_changed() {
	ui_nodes_recompile_mat       = true;
	ui_nodes_recompile_mat_final = true;
}

void ui_nodes_register_socket_menu(char *type, ui_nodes_socket_menu_t menu) {
	ui_nodes_socket_menu_t *m = calloc(1, sizeof(ui_nodes_socket_menu_t));
	*m                        = menu;
	any_map_set(ui_nodes_socket_menus, type, m);
}

enum {
	UI_NODES_RESIZE_LEFT   = 1,
	UI_NODES_RESIZE_RIGHT  = 2,
	UI_NODES_RESIZE_TOP    = 4,
	UI_NODES_RESIZE_BOTTOM = 8
};

static i32              ui_nodes_resizing     = -1;
static i32              ui_nodes_resize_edges = 0;
static f32              ui_nodes_resize_from[6];
static i32              ui_nodes_color_open = -1;
static i32              ui_nodes_color_node = -1;
static f32              ui_nodes_color_rgb[3];
static ui_color_state_t ui_nodes_color_state;
static ui_node_t       *ui_nodes_renamed     = NULL;
static char            *ui_nodes_rename_text = NULL;

static void ui_nodes_rename_box() {
	char *name = ui_text_input(&ui_nodes_rename_text, tr("Name"), UI_ALIGN_LEFT, true, false);
	if (ui_icon_button(tr("OK"), ICON_CHECK, UI_ALIGN_CENTER)) {
		ui_nodes_push_undo(NULL);
		ui_nodes_renamed->name = string_copy(name);
		ui_box_hide();
		ui_nodes_hwnd->redraws = 2;
	}
}

static void ui_nodes_rename(void *_) {
	ui_end_input();
	ui_box_show_custom(&ui_nodes_rename_box, 400, 120, NULL, true, tr("Rename"));
}

void ui_nodes_style_menu(ui_node_t *node) {
	if (ui_menu_button(tr("Rename"), "", ICON_EDIT)) {
		ui_nodes_renamed     = node;
		ui_nodes_rename_text = string_copy(node->name);
		sys_notify_on_next_frame(&ui_nodes_rename, NULL);
	}
	if (ui_menu_button(tr("Color"), "", ICON_PALETTE)) {
		ui_nodes_push_undo(NULL);
		ui_nodes_color_open    = node->id;
		ui_nodes_hwnd->redraws = 2;
	}
}

// Opens the color picker of ui_nodes_style_menu, called from a custom button of the node
void ui_nodes_style_update(ui_node_t *node) {
	if (ui_nodes_color_open == node->id) {
		ui_nodes_color_open   = -1;
		ui_nodes_color_node   = node->id;
		ui_nodes_color_rgb[0] = ui_color_r(node->color) / 255.0;
		ui_nodes_color_rgb[1] = ui_color_g(node->color) / 255.0;
		ui_nodes_color_rgb[2] = ui_color_b(node->color) / 255.0;
		ui_nodes_rgba_popup(&ui_nodes_color_state, ui_nodes_color_rgb, g_ui->input_x - g_ui->_window_x, g_ui->input_y - g_ui->_window_y);
	}
	if (ui_nodes_color_node == node->id && !ui_nodes_popup_open()) {
		ui_nodes_color_node = -1;
	}
	if (ui_nodes_color_node == node->id) {
		node->color = color_from_floats(ui_nodes_color_rgb[0], ui_nodes_color_rgb[1], ui_nodes_color_rgb[2], 1.0);
	}
}

// Bottom of the header line, truncated like draw_filled_rect does
f32 ui_nodes_header_bottom(ui_node_t *node) {
	return (int)(UI_NODE_Y(node) + UI_LINE_H() - ui_p(3)) + (int)ui_p(3);
}

static void ui_nodes_fill_corner(f32 cx, f32 cy, f32 r, f32 dir_x) {
	i32 steps = 4;
	for (i32 i = 0; i < steps; ++i) {
		f32 a0 = (math_pi() / 2.0) * i / steps;
		f32 a1 = (math_pi() / 2.0) * (i + 1) / steps;
		draw_filled_triangle(cx, cy, cx + dir_x * math_cos(a0) * r, cy + math_sin(a0) * r, cx + dir_x * math_cos(a1) * r, cy + math_sin(a1) * r);
	}
}

// Fills a rect with the bottom corners rounded like the node body, the corner images
// would blend a translucent color much fainter than the rects
void ui_nodes_fill_rounded_bottom(f32 x, f32 y, f32 w, f32 h) {
	i32 r = g_ui->filled_round_corner_image.width;
	if (r <= 0 || h < r || w < r * 2) {
		draw_filled_rect(x, y, w, h);
		return;
	}
	draw_filled_rect(x, y, w, h - r);
	draw_filled_rect(x + r, y + h - r, w - r * 2, r);
	ui_nodes_fill_corner(x + r, y + h - r, r, -1);
	ui_nodes_fill_corner(x + w - r, y + h - r, r, 1);
}

static void ui_nodes_draw_grip(f32 x, f32 y, f32 grip) {
	i32 r = g_ui->filled_round_corner_image.width;
	if (r <= 0 || r * 2 > grip) {
		draw_filled_triangle(x - grip, y, x, y - grip, x, y);
		return;
	}
	draw_filled_triangle(x - grip, y, x - r, y, x - r, y - r);
	draw_filled_triangle(x - grip, y, x - r, y - r, x, y - grip);
	draw_filled_triangle(x - r, y - r, x, y - r, x, y - grip);
	draw_scaled_image(&g_ui->filled_round_corner_image, x, y, -r, -r);
}

// Edges and bottom right grip of a node, height is in lines, returns true while one is hovered or dragged
bool ui_nodes_resize(ui_node_t *node, f32 *height, f32 min_w, f32 min_h) {
	ui_node_canvas_t *canvas = ui_nodes_get_canvas(true);
	ui_nodes_t       *nodes  = ui_nodes_get_nodes();
	// Whole pixels like the node body drawn by ui_draw_rect
	f32 x    = (int)UI_NODE_X(node);
	f32 y    = (int)UI_NODE_Y(node);
	f32 w    = (int)UI_NODE_W(node);
	f32 h    = (int)UI_NODE_H(canvas, node);
	f32 grip = UI_LINE_H() * 0.6;
	f32 edge = 5;
	draw_set_color(node->color);
	ui_nodes_draw_grip(x + w, y + h, grip);

	i32 edges = 0;
	if (ui_nodes_resizing == node->id) {
		edges = ui_nodes_resize_edges;
	}
	else if (g_ui->input_enabled) {
		f32  mx       = g_ui->input_x - g_ui->_window_x;
		f32  my       = g_ui->input_y - g_ui->_window_y;
		bool inside_x = mx >= x && mx < x + w;
		bool inside_y = my >= y && my < y + h;
		if (mx >= x + w - grip && mx < x + w + edge && my >= y + h - grip && my < y + h + edge) {
			edges = UI_NODES_RESIZE_RIGHT | UI_NODES_RESIZE_BOTTOM;
		}
		else if (inside_y && mx >= x - edge && mx < x) {
			edges = UI_NODES_RESIZE_LEFT;
		}
		else if (inside_y && mx >= x + w && mx < x + w + edge) {
			edges = UI_NODES_RESIZE_RIGHT;
		}
		else if (inside_x && my >= y - edge && my < y) {
			edges = UI_NODES_RESIZE_TOP;
		}
		else if (inside_x && my >= y + h && my < y + h + edge) {
			edges = UI_NODES_RESIZE_BOTTOM;
		}
		if (edges != 0 && g_ui->input_started) {
			ui_nodes_resizing       = node->id;
			ui_nodes_resize_edges   = edges;
			ui_nodes_resize_from[0] = g_ui->input_x;
			ui_nodes_resize_from[1] = g_ui->input_y;
			ui_nodes_resize_from[2] = node->x;
			ui_nodes_resize_from[3] = node->y;
			ui_nodes_resize_from[4] = node->width != 0 ? node->width : 140;
			ui_nodes_resize_from[5] = *height;
			// The canvas right edge resize and box selection stay off, nothing is selected so nothing moves
			ui_nodes_node_resize             = NULL;
			nodes->nodes_drag                = true;
			nodes->nodes_selected_id->length = 0;
			g_ui->input_started              = false;
		}
	}

	bool horizontal = edges & (UI_NODES_RESIZE_LEFT | UI_NODES_RESIZE_RIGHT);
	bool vertical   = edges & (UI_NODES_RESIZE_TOP | UI_NODES_RESIZE_BOTTOM);
	if (horizontal || vertical) {
		iron_mouse_set_cursor(horizontal && vertical ? IRON_CURSOR_SIZENWSE : horizontal ? IRON_CURSOR_SIZEWE : IRON_CURSOR_SIZENS);
	}
	if (ui_nodes_resizing != node->id) {
		return edges != 0;
	}
	if (!g_ui->input_down) {
		ui_nodes_resizing = -1;
		return edges != 0;
	}

	f32 dx     = (g_ui->input_x - ui_nodes_resize_from[0]) / UI_NODES_SCALE();
	f32 dy     = (g_ui->input_y - ui_nodes_resize_from[1]) / UI_NODES_SCALE();
	f32 from_w = ui_nodes_resize_from[4];
	f32 from_h = ui_nodes_resize_from[5];
	f32 line   = UI_LINE_H() / UI_NODES_SCALE();
	if (edges & UI_NODES_RESIZE_RIGHT) {
		node->width = math_max(min_w, from_w + dx);
	}
	if (edges & UI_NODES_RESIZE_LEFT) {
		node->width = math_max(min_w, from_w - dx);
		node->x     = ui_nodes_resize_from[2] + from_w - node->width;
	}
	if (edges & UI_NODES_RESIZE_BOTTOM) {
		*height = math_max(min_h, from_h + dy / line);
	}
	if (edges & UI_NODES_RESIZE_TOP) {
		*height = math_max(min_h, from_h - dy / line);
		node->y = ui_nodes_resize_from[3] + (from_h - *height) * line;
	}
	ui_nodes_hwnd->redraws = 2;
	return true;
}

// Swaps the sockets at from and to with their links, to -1 removes the socket at from
void ui_nodes_remap_socket(ui_node_canvas_t *canvas, ui_node_t *node, bool is_input, i32 from, i32 to) {
	ui_node_socket_t_array_t *sockets = is_input ? node->inputs : node->outputs;
	if (from >= sockets->length || to >= sockets->length) {
		return;
	}
	i32 i = 0;
	while (i < canvas->links->length) {
		ui_node_link_t *l     = canvas->links->buffer[i];
		i32            *index = is_input && l->to_id == node->id ? &l->to_socket : !is_input && l->from_id == node->id ? &l->from_socket : NULL;
		if (index != NULL && to == -1 && *index == from) {
			array_splice(canvas->links, i, 1);
			continue;
		}
		if (index != NULL && to == -1 && *index > from) {
			(*index)--;
		}
		else if (index != NULL && to != -1 && *index == from) {
			*index = to;
		}
		else if (index != NULL && to != -1 && *index == to) {
			*index = from;
		}
		i++;
	}
	if (to == -1) {
		array_splice(sockets, from, 1);
		return;
	}
	ui_node_socket_t *s   = sockets->buffer[from];
	sockets->buffer[from] = sockets->buffer[to];
	sockets->buffer[to]   = s;
}

bool ui_nodes_set_socket_type(ui_node_socket_t *socket, char *type) {
	if (string_equals(socket->type, type)) {
		return false;
	}
	socket->type          = type;
	socket->color         = nodes_material_get_socket_color(type);
	socket->default_value = nodes_material_get_socket_default_value(type);
	return true;
}

u8_array_t *ui_nodes_enum_data(string_array_t *names) {
	size_t len = strlen(tr("None")) + 1;
	for (i32 i = 0; i < names->length; ++i) {
		len += strlen(names->buffer[i]) + 1;
	}
	char *data = calloc(1, len);
	for (i32 i = 0; i < names->length; ++i) {
		if (i > 0) {
			strcat(data, "\n");
		}
		strcat(data, names->buffer[i]);
	}
	if (data[0] == '\0') {
		strcat(data, tr("None")); // Empty enum data falls back to the node type's list
	}
	u8_array_t *result = u8_array_create_from_string(data);
	free(data);
	return result;
}

char *ui_nodes_enum_entry(char *data, i32 index) {
	char *entry = data;
	for (; index > 0 && entry != NULL; --index) {
		entry = strchr(entry, '\n');
		if (entry != NULL) {
			entry++;
		}
	}
	if (entry == NULL) {
		return NULL;
	}
	char  *end = strchr(entry, '\n');
	size_t len = end != NULL ? (size_t)(end - entry) : strlen(entry);
	char  *s   = string_tmp_alloc(len + 1);
	memcpy(s, entry, len);
	s[len] = '\0';
	return s;
}

// Puts new data in an enum button, the selected entry is followed by its name
bool ui_nodes_enum_update(ui_node_button_t *but, string_array_t *names) {
	u8_array_t *data = ui_nodes_enum_data(names);
	i32         from = (i32)but->default_value->buffer[0];
	i32         to   = from;
	bool        diff = but->data == NULL || strcmp((char *)but->data->buffer, (char *)data->buffer) != 0;
	if (diff && but->data != NULL) {
		char *name = ui_nodes_enum_entry((char *)but->data->buffer, from);
		i32   i    = name != NULL ? string_array_index_of(names, name) : -1;
		if (i > -1) {
			to = i;
		}
	}
	if (diff) {
		but->data = data;
	}
	if (to >= names->length) {
		to = names->length - 1;
	}
	if (to < 0) {
		to = 0;
	}
	but->default_value->buffer[0] = to;
	return diff || to != from;
}

void ui_nodes_draw_dashed_link(f32 x1, f32 y1, f32 x2, f32 y2) {
	ui_t *current = ui_get_current();
	draw_set_color(current->ops->theme->LABEL_COL);
	i32 n = current->ops->theme->LINK_STYLE == UI_LINK_STYLE_CUBIC_BEZIER ? 32 : 1;
	f32 xy[(32 + 1) * 2];
	f32 cx1 = x1 + fabs(x1 - x2) / 2.0;
	f32 cx2 = x2 - fabs(x1 - x2) / 2.0;
	for (i32 i = 0; i <= n; ++i) { // Same curve as ui_draw_link, a straight line has only the end points
		f32 t         = (f32)i / n;
		f32 u         = 1.0 - t;
		xy[i * 2]     = u * u * u * x1 + 3 * u * u * t * cx1 + 3 * u * t * t * cx2 + t * t * t * x2;
		xy[i * 2 + 1] = u * u * u * y1 + 3 * u * u * t * y1 + 3 * u * t * t * y2 + t * t * t * y2;
	}
	f32_array_t pts = {.buffer = xy, .length = (n + 1) * 2};
	util_draw_dashed_lines(&pts, false);
}

void ui_nodes_push_undo(ui_node_canvas_t *last_canvas) {
	if (last_canvas == NULL) {
		last_canvas = ui_nodes_get_canvas(true);
	}
	i32 canvas_group = -1;
	if (ui_nodes_canvas_type != CANVAS_TYPE_BRUSH && ui_nodes_group_stack->length > 0) {
		canvas_group = array_index_of(ui_nodes_groups(), ui_nodes_group_stack->buffer[ui_nodes_group_stack->length - 1]);
	}
	ui_dock_redraw(TAB_AREA_SIDEBAR0);
	history_edit_nodes(last_canvas, ui_nodes_canvas_type, canvas_group);
}

void ui_viewnodes_on_node_remove(ui_node_t *n) {
	gpu_texture_t *img = any_imap_get(g_context->node_preview_map, n->id);
	if (img != NULL) {
		gpu_delete_texture(img);
		imap_delete(g_context->node_preview_map, n->id);
	}
}

void ui_viewnodes_on_node_changed(ui_node_t *n) {
	ui_nodes_node_changed = n;
}

void ui_nodes_capture_output() {
	ui_nodes_t       *ui_nodes = ui_nodes_get_nodes();
	ui_node_canvas_t *c        = ui_nodes_get_canvas(true);
	ui_node_t        *sel      = ui_get_node(c->nodes, ui_nodes->nodes_selected_id->buffer[0]);
	util_texture_capture_output(ui_nodes_get_node_preview_image(sel), "node_preview");
}

// Reuses the textures tab export, png or jpg for 8 bit images and exr for float ones
void ui_nodes_save_image(gpu_texture_t *img, char *name) {
	_tab_textures_draw_img = img;
	ui_files_filename      = string_copy(name);
	bool hdr               = img->format == GPU_TEXTURE_FORMAT_RGBA64 || img->format == GPU_TEXTURE_FORMAT_RGBA128;
	ui_files_show(hdr ? "exr" : "png,jpg", true, false, &tab_textures_draw_export);
}

void ui_viewnodes_on_canvas_capture_output(void *_) {
	ui_nodes_capture_output();
}

void ui_viewnodes_on_canvas_released_duplicate(void *_) {
	ui_nodes_hwnd->redraws   = 2;
	ui_is_copy               = true;
	ui_is_paste              = true;
	ui_nodes_is_node_menu_op = true;
}

void ui_viewnodes_on_canvas_delete_on_next_frame(void *_) {
	ui_nodes_hwnd->redraws   = 2;
	g_ui->is_delete_down     = true;
	ui_nodes_is_node_menu_op = true;
}

void ui_viewnodes_on_canvas_delete(void *_) {
	sys_notify_on_end_frame(&ui_viewnodes_on_canvas_delete_on_next_frame, NULL);
}

void ui_viewnodes_on_canvas_paste(void *_) {
	ui_nodes_hwnd->redraws   = 2;
	ui_is_paste              = true;
	ui_nodes_is_node_menu_op = true;
}

void ui_viewnodes_on_canvas_copy(void *_) {
	ui_is_copy               = true;
	ui_nodes_is_node_menu_op = true;
}

void ui_viewnodes_on_canvas_cut(void *_) {
	ui_nodes_hwnd->redraws   = 2;
	ui_is_copy               = true;
	ui_is_cut                = true;
	ui_nodes_is_node_menu_op = true;
}

void ui_nodes_recompile() {
	nodes_mesh_refresh();

	if (ui_nodes_canvas_type == CANVAS_TYPE_MESH) {
		// Meshes are rebuilt once the change is done
		if (ui_nodes_recompile_mat_final) {
			if (ui_nodes_group_stack->length > 0) {
				nodes_mesh_update_all();
			}
			else {
				nodes_mesh_update(g_context->paint_object, false);
			}
		}
		ui_nodes_recompile_mat       = false;
		ui_nodes_recompile_mat_final = false;
		return;
	}

	if (ui_nodes_recompile_mat) {
		if (ui_nodes_canvas_type == CANVAS_TYPE_BRUSH) {
			make_material_parse_brush();
			util_render_make_brush_preview();
			if (slot_layer_is_path(g_context->layer)) {
				util_layer_repaint_path(g_context->layer);
			}
			ui_dock_redraw(TAB_AREA_SIDEBAR1);
		}
		else {
			if (layers_is_fill_material()) {
				if (!ui_nodes_recompile_mat_final) {
					layers_update_fill_layers_live();
				}
			}
			else if (layers_is_path_material()) {
				layers_update_path_layers();
			}
			else {
				util_render_make_material_preview();
			}

			if (ui_view2d_show && ui_view2d_type == VIEW_2D_TYPE_NODE) {
				ui_view2d_hwnd->redraws = 2;
			}
		}

		ui_dock_redraw(TAB_AREA_SIDEBAR1);
		if (g_context->split_view) {
			g_context->ddirty = 2;
		}

		ui_nodes_recompile_mat = false;
	}
	else if (ui_nodes_recompile_mat_final) {
		if (ui_nodes_canvas_type == CANVAS_TYPE_MATERIAL) {
			paint_node_release_orphan();
		}
		make_material_parse_paint_material(true);

		if (ui_nodes_canvas_type == CANVAS_TYPE_MATERIAL) {
			if (layers_is_fill_material()) {
				layers_update_fill_layers_keep_paint();
				util_render_make_material_preview();
			}
			if (layers_is_path_material()) {
				layers_update_path_layers();
				util_render_make_material_preview();
			}
			tab_meshes_refresh_overrides(g_context->material);
		}

		bool decal = context_is_decal();
		if (decal) {
			util_render_make_decal_preview();
		}

		ui_dock_redraw(TAB_AREA_SIDEBAR0);
		ui_nodes_recompile_mat_final = false;
	}
}

ui_node_t *ui_nodes_make_group_node(ui_node_canvas_t *group_canvas, ui_nodes_t *nodes, ui_node_canvas_t *canvas) {
	ui_node_t *def = ui_nodes_canvas_type == CANVAS_TYPE_MESH ? nodes_mesh_group_def : nodes_material_group->buffer[0];
	return ui_nodes_make_group_node_from(def, group_canvas, nodes, canvas);
}

ui_node_t *ui_nodes_make_group_node_from(ui_node_t *def, ui_node_canvas_t *group_canvas, ui_nodes_t *nodes, ui_node_canvas_t *canvas) {
	ui_node_t *node         = util_clone_canvas_node(def);
	node->name              = string_copy(group_canvas->name);
	node->id                = ui_next_node_id(canvas->nodes);
	node->x                 = ui_nodes_get_node_x();
	node->y                 = ui_nodes_get_node_y();
	ui_node_t *group_input  = NULL;
	ui_node_t *group_output = NULL;
	for (i32 i = 0; i < group_canvas->nodes->length; ++i) {
		ui_node_t *n = group_canvas->nodes->buffer[i];
		if (string_equals(n->type, "GROUP_INPUT")) {
			group_input = n;
		}
		else if (string_equals(n->type, "GROUP_OUTPUT")) {
			group_output = n;
		}
	}
	if (group_input != NULL && group_output != NULL) {
		for (i32 i = 0; i < group_input->outputs->length; ++i) {
			ui_node_socket_t *soc = group_input->outputs->buffer[i];
			ui_node_socket_t *s =
			    nodes_material_create_socket(nodes, node, soc->name, soc->type, canvas, soc->min, soc->max, f32_array_create_from_array(soc->default_value));
			s->color   = soc->color;
			s->display = soc->display;
			any_array_push(node->inputs, s);
		}
		for (i32 i = 0; i < group_output->inputs->length; ++i) {
			ui_node_socket_t *soc = group_output->inputs->buffer[i];
			ui_node_socket_t *s =
			    nodes_material_create_socket(nodes, node, soc->name, soc->type, canvas, soc->min, soc->max, f32_array_create_from_array(soc->default_value));
			s->color   = soc->color;
			s->display = soc->display;
			any_array_push(node->outputs, s);
		}
	}
	return node;
}

void ui_nodes_make_node_preview(ui_node_t *node) {
	g_context->node_preview_name = string_copy(node->name);

	if (string_equals(node->type, "LAYER") || string_equals(node->type, "LAYER_MASK") || string_equals(node->type, "PAINT") ||
	    string_equals(node->type, "MATERIAL") || string_equals(node->type, "OUTPUT_MATERIAL_PBR")) {
		return;
	}

	if (ui_nodes_canvas_type != CANVAS_TYPE_MATERIAL) {
		return;
	}

	ui_node_canvas_t  *current_canvas = ui_nodes_get_canvas(true);
	ui_node_t_array_t *nodes          = current_canvas->nodes;
	if (array_index_of(nodes, node) == -1) {
		return;
	}

	ui_node_canvas_t  *group_canvas  = ui_nodes_group_stack->length > 0 ? ui_nodes_group_stack->buffer[ui_nodes_group_stack->length - 1]->canvas : NULL;
	ui_node_t_array_t *group_parents = ui_nodes_group_parents();

	if (string_equals(node->type, "TEX_SKY")) {
		gpu_texture_t *current = _draw_current;
		bool           in_use  = gpu_in_use;
		if (in_use) {
			draw_end();
		}
		char *id = make_material_node_preview_id(node, group_parents);
		sky_texture_node_bake(node, group_canvas, group_parents, id);
		if (in_use) {
			draw_begin(current, false, 0);
		}
		ui_nodes_hwnd->redraws  = 2;
		ui_view2d_hwnd->redraws = 2;
		i32 socket              = i32_imap_get(g_context->node_preview_socket_map, node->id);
		if (socket <= 0 && nodes_mesh_link(current_canvas, node, 0) == NULL) {
			array_free(group_parents);
			free(group_parents);
			return;
		}
	}

	i32            pw  = string_equals(node->type, "TEX_SKY") ? config_get_texture_res_x() : util_render_node_preview_size;
	i32            ph  = string_equals(node->type, "TEX_SKY") ? math_max(config_get_texture_res_y() / 2, 1) : util_render_node_preview_size;
	gpu_texture_t *img = any_imap_get(g_context->node_preview_map, node->id);
	if (img == NULL || img->width != pw || img->height != ph) {
		if (img != NULL) {
			gpu_delete_texture(img);
		}
		img = gpu_create_render_target(pw, ph, GPU_TEXTURE_FORMAT_RGBA32);
		any_imap_set(g_context->node_preview_map, node->id, img);
	}

	ui_nodes_hwnd->redraws = 2;
	util_render_make_node_preview(current_canvas, node, img, group_canvas, group_canvas != NULL ? group_parents : NULL);
	array_free(group_parents);
	free(group_parents);
}

ui_node_t *ui_nodes_make_node(ui_node_t *n, ui_nodes_t *nodes, ui_node_canvas_t *canvas) {
	ui_node_t *node = calloc(1, sizeof(ui_node_t));
	node->id        = ui_next_node_id(canvas->nodes);
	node->name      = string_copy(n->name);
	node->type      = string_copy(n->type);
	node->x         = ui_nodes_get_node_x();
	node->y         = ui_nodes_get_node_y();
	node->color     = n->color;
	node->inputs    = any_array_create_from_raw((void *[]){}, 0);
	node->outputs   = any_array_create_from_raw((void *[]){}, 0);
	node->buttons   = any_array_create_from_raw((void *[]){}, 0);
	node->width     = n->width;
	node->flags     = g_config->node_previews ? UI_NODE_FLAG_PREVIEW : UI_NODE_FLAG_NONE;
	i32 count       = 0;
	for (i32 i = 0; i < n->inputs->length; ++i) {
		ui_node_socket_t *soc = calloc(1, sizeof(ui_node_socket_t));
		soc->id               = ui_get_socket_id(canvas->nodes) + count;
		count++;
		soc->node_id       = node->id;
		soc->name          = string_copy(n->inputs->buffer[i]->name);
		soc->type          = string_copy(n->inputs->buffer[i]->type);
		soc->color         = n->inputs->buffer[i]->color;
		soc->default_value = f32_array_create_from_array(n->inputs->buffer[i]->default_value);
		soc->min           = n->inputs->buffer[i]->min;
		soc->max           = n->inputs->buffer[i]->max;
		soc->precision     = n->inputs->buffer[i]->precision;
		soc->display       = n->inputs->buffer[i]->display;
		any_array_push(node->inputs, soc);
	}
	for (i32 i = 0; i < n->outputs->length; ++i) {
		ui_node_socket_t *soc = calloc(1, sizeof(ui_node_socket_t));
		soc->id               = ui_get_socket_id(canvas->nodes) + count;
		count++;
		soc->node_id       = node->id;
		soc->name          = string_copy(n->outputs->buffer[i]->name);
		soc->type          = string_copy(n->outputs->buffer[i]->type);
		soc->color         = n->outputs->buffer[i]->color;
		soc->default_value = f32_array_create_from_array(n->outputs->buffer[i]->default_value);
		soc->min           = n->outputs->buffer[i]->min;
		soc->max           = n->outputs->buffer[i]->max;
		soc->precision     = n->outputs->buffer[i]->precision;
		soc->display       = n->outputs->buffer[i]->display;
		any_array_push(node->outputs, soc);
	}
	for (i32 i = 0; i < n->buttons->length; ++i) {
		ui_node_button_t *but = calloc(1, sizeof(ui_node_button_t));
		but->name             = string_copy(n->buttons->buffer[i]->name);
		but->type             = string_copy(n->buttons->buffer[i]->type);
		but->output           = n->buttons->buffer[i]->output;
		but->default_value    = f32_array_create_from_array(n->buttons->buffer[i]->default_value);
		if (n->buttons->buffer[i]->data != NULL) {
			but->data = u8_array_create_from_array(n->buttons->buffer[i]->data);
		}
		but->min       = n->buttons->buffer[i]->min;
		but->max       = n->buttons->buffer[i]->max;
		but->precision = n->buttons->buffer[i]->precision;
		but->height    = n->buttons->buffer[i]->height;
		any_array_push(node->buttons, but);
	}
	ui_nodes_node_changed = node;
	return node;
}
