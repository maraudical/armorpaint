
#include "../global.h"

#define BROADCAST_NODE_BUTTON_NAME 0
#define BROADCAST_NODE_BUTTON_TYPE 1

static char *broadcast_node_types[] = {"RGBA", "VECTOR", "VALUE"};

static char *broadcast_node_name(ui_node_t *node) {
	return (char *)node->buttons->buffer[BROADCAST_NODE_BUTTON_NAME]->default_value->buffer;
}

static ui_node_t *broadcast_node_find(ui_node_t_array_t *nodes, char *name) {
	for (i32 i = 0; name != NULL && i < nodes->length; ++i) {
		ui_node_t *n = nodes->buffer[i];
		if (string_equals(n->type, "BROADCAST") && string_equals(broadcast_node_name(n), name)) {
			return n;
		}
	}
	return NULL;
}

static char *receiver_node_channel(ui_node_t *node) {
	ui_node_button_t *but = node->buttons->buffer[0];
	return but->data != NULL ? ui_nodes_enum_entry((char *)but->data->buffer, (i32)but->default_value->buffer[0]) : NULL;
}

static ui_node_t *receiver_node_broadcast(ui_node_t_array_t *nodes, ui_node_t *node) {
	return broadcast_node_find(nodes, receiver_node_channel(node));
}

// Whether target feeds node, following links and receivers to their broadcasts
static bool receiver_node_feeds(ui_node_t *node, ui_node_t *target, ui_node_t_array_t *visited) {
	if (node == target) {
		return true;
	}
	if (array_index_of(visited, node) >= 0) {
		return false;
	}
	any_array_push(visited, node);
	for (i32 i = 0; i < parser_material_links->length; ++i) {
		ui_node_link_t *l = parser_material_links->buffer[i];
		if (l->to_id != node->id) {
			continue;
		}
		ui_node_t *from = parser_material_get_node(l->from_id);
		if (from != NULL && receiver_node_feeds(from, target, visited)) {
			return true;
		}
	}
	if (string_equals(node->type, "RECEIVER")) {
		ui_node_t *broadcast = receiver_node_broadcast(parser_material_nodes, node);
		return broadcast != NULL && receiver_node_feeds(broadcast, target, visited);
	}
	return false;
}

// The broadcast this receiver reads, NULL when the receiver feeds back into it: the parser marks an output as parsed before
// writing it, so a loop would read the receiver's result before it is declared and the shader would not compile
static ui_node_t *receiver_node_source(ui_node_t *node) {
	ui_node_t *broadcast = receiver_node_broadcast(parser_material_nodes, node);
	if (broadcast == NULL) {
		return NULL;
	}
	ui_node_t_array_t *visited = any_array_create(0);
	bool               loop    = receiver_node_feeds(broadcast, node, visited);
	array_delete(visited);
	return loop ? NULL : broadcast;
}

char *receiver_node_vector(ui_node_t *node, ui_node_socket_t *socket) {
	ui_node_t *broadcast = receiver_node_source(node);
	if (broadcast == NULL) {
		return "float3(0.0, 0.0, 0.0)";
	}
	ui_node_socket_t *inp = broadcast->inputs->buffer[0];
	if (string_equals(inp->type, "VALUE")) {
		return parser_material_to_vec3(parser_material_parse_value_input(inp, false));
	}
	return parser_material_parse_vector_input(inp);
}

char *receiver_node_value(ui_node_t *node, ui_node_socket_t *socket) {
	ui_node_t *broadcast = receiver_node_source(node);
	if (broadcast == NULL) {
		return "0.0";
	}
	return parser_material_parse_value_input(broadcast->inputs->buffer[0], false);
}

static void broadcast_node_draw_link(ui_node_t *broadcast, ui_node_t *receiver) {
	ui_nodes_draw_dashed_link(UI_NODE_X(broadcast) + UI_NODE_W(broadcast), UI_NODE_Y(broadcast) + UI_LINE_H() / 2.0, UI_NODE_X(receiver),
	                          UI_NODE_Y(receiver) + UI_LINE_H() / 2.0);
}

static void broadcast_node_selection_links(ui_node_canvas_t *canvas, ui_node_t *node) {
	for (i32 i = 0; i < canvas->nodes->length; ++i) {
		ui_node_t *n = canvas->nodes->buffer[i];
		if (string_equals(n->type, "RECEIVER") && receiver_node_broadcast(canvas->nodes, n) == node) {
			broadcast_node_draw_link(node, n);
		}
	}
}

static void receiver_node_selection_links(ui_node_canvas_t *canvas, ui_node_t *node) {
	ui_node_t *broadcast = receiver_node_broadcast(canvas->nodes, node);
	// A selected broadcast draws the link itself
	if (broadcast != NULL && i32_array_index_of(ui_nodes_get_nodes()->nodes_selected_id, broadcast->id) == -1) {
		broadcast_node_draw_link(broadcast, node);
	}
}

static bool broadcast_node_name_taken(ui_node_canvas_t *canvas, ui_node_t *node, char *name) {
	for (i32 i = 0; i < canvas->nodes->length; ++i) {
		ui_node_t *n = canvas->nodes->buffer[i];
		if (n == node) {
			return false;
		}
		if (string_equals(n->type, "BROADCAST") && string_equals(broadcast_node_name(n), name)) {
			return true;
		}
	}
	return false;
}

void broadcast_node_button(i32 node_id) {
	ui_node_canvas_t *canvas  = ui_nodes_get_canvas(true);
	ui_node_t        *node    = ui_get_node(canvas->nodes, node_id);
	i32               t       = (i32)node->buttons->buffer[BROADCAST_NODE_BUTTON_TYPE]->default_value->buffer[0];
	bool              changed = ui_nodes_set_socket_type(node->inputs->buffer[0], broadcast_node_types[t < 0 || t > 2 ? 0 : t]);

	// New and duplicated broadcasts get a name of their own, the one being typed is left alone
	char *name = broadcast_node_name(node);
	if (name[0] == '\0' || (!g_ui->is_typing && broadcast_node_name_taken(canvas, node, name))) {
		for (i32 n = 1; broadcast_node_name_taken(canvas, NULL, name = string("%s %d", tr("Channel"), n)); ++n) {
		}
		f32_array_t *value = node->buttons->buffer[BROADCAST_NODE_BUTTON_NAME]->default_value;
		value->buffer      = (void *)name;
		value->length      = strlen(name) + 1;
		changed            = true;
	}
	if (changed) {
		ui_nodes_canvas_changed();
		ui_nodes_hwnd->redraws = 2;
	}
}

void receiver_node_button(i32 node_id) {
	ui_node_canvas_t *canvas = ui_nodes_get_canvas(true);
	ui_node_t        *node   = ui_get_node(canvas->nodes, node_id);
	string_array_t   *names  = string_array_create(0);
	for (i32 i = 0; i < canvas->nodes->length; ++i) {
		ui_node_t *n = canvas->nodes->buffer[i];
		if (string_equals(n->type, "BROADCAST") && string_array_index_of(names, broadcast_node_name(n)) == -1) {
			string_array_push(names, broadcast_node_name(n));
		}
	}
	bool       changed   = ui_nodes_enum_update(node->buttons->buffer[0], names);
	ui_node_t *broadcast = receiver_node_broadcast(canvas->nodes, node);
	if (broadcast != NULL) {
		changed |= ui_nodes_set_socket_type(node->outputs->buffer[0], broadcast->inputs->buffer[0]->type);
	}
	if (changed) {
		ui_nodes_canvas_changed();
		ui_nodes_hwnd->redraws = 2;
	}
}

static ui_node_socket_t *broadcast_node_socket(char *name) {
	return ui_node_socket_create((ui_node_socket_t){.id            = 0,
	                                                .node_id       = 0,
	                                                .name          = name,
	                                                .type          = "RGBA",
	                                                .color         = nodes_material_get_socket_color("RGBA"),
	                                                .default_value = nodes_material_get_socket_default_value("RGBA"),
	                                                .min           = 0.0,
	                                                .max           = 1.0,
	                                                .precision     = 100,
	                                                .display       = 0});
}

// Sync of the node, drawn without height
static ui_node_button_t *broadcast_node_sync_button(char *name) {
	return ui_node_button_create((ui_node_button_t){.name          = name,
	                                                .type          = "CUSTOM",
	                                                .output        = -1,
	                                                .default_value = f32_array_create_x(0),
	                                                .data          = NULL,
	                                                .min           = 0.0,
	                                                .max           = 1.0,
	                                                .precision     = 100,
	                                                .height        = 0});
}

void broadcast_node_init() {

	ui_node_t *broadcast_node_def = ui_node_create(
	    (ui_node_t){.id      = 0,
	                .name    = _tr("Broadcast"),
	                .type    = "BROADCAST",
	                .x       = 0,
	                .y       = 0,
	                .color   = 0xff62676d,
	                .inputs  = any_array_create_from_raw((void *[]){broadcast_node_socket(_tr("Input"))}, 1),
	                .outputs = any_array_create_from_raw((void *[]){}, 0),
	                .buttons = any_array_create_from_raw(
	                    (void *[]){
	                        ui_node_button_create((ui_node_button_t){.name          = _tr("Name"),
	                                                                 .type          = "STRING",
	                                                                 .output        = -1,
	                                                                 .default_value = f32_array_create_x(0),
	                                                                 .data          = NULL,
	                                                                 .min           = 0.0,
	                                                                 .max           = 1.0,
	                                                                 .precision     = 100,
	                                                                 .height        = 0}),
	                        ui_node_button_create(
	                            (ui_node_button_t){.name          = _tr("Type"),
	                                               .type          = "ENUM",
	                                               .output        = -1,
	                                               .default_value = f32_array_create_x(0),
	                                               .data = u8_array_create_from_string(string_tmp("%s\n%s\n%s", _tr("Color"), _tr("Vector"), _tr("Value"))),
	                                               .min  = 0.0,
	                                               .max  = 1.0,
	                                               .precision = 100,
	                                               .height    = 0}),
	                        broadcast_node_sync_button("broadcast_node_button"),
	                    },
	                    3),
	                .width = 0,
	                .flags = 0});

	ui_node_t *receiver_node_def = ui_node_create(
	    (ui_node_t){.id      = 0,
	                .name    = _tr("Receiver"),
	                .type    = "RECEIVER",
	                .x       = 0,
	                .y       = 0,
	                .color   = 0xff62676d,
	                .inputs  = any_array_create_from_raw((void *[]){}, 0),
	                .outputs = any_array_create_from_raw((void *[]){broadcast_node_socket(_tr("Output"))}, 1),
	                .buttons = any_array_create_from_raw(
	                    (void *[]){
	                        ui_node_button_create((ui_node_button_t){.name          = _tr("Broadcast"),
	                                                                 .type          = "ENUM",
	                                                                 .output        = -1,
	                                                                 .default_value = f32_array_create_x(0),
	                                                                 .data          = ui_nodes_enum_data(string_array_create(0)),
	                                                                 .min           = 0.0,
	                                                                 .max           = 1.0,
	                                                                 .precision     = 100,
	                                                                 .height        = 0}),
	                        broadcast_node_sync_button("receiver_node_button"),
	                    },
	                    2),
	                .width = 0,
	                .flags = 0});

	any_array_push(nodes_material_utilities, broadcast_node_def);
	any_array_push(nodes_material_utilities, receiver_node_def);
	any_map_set(parser_material_node_vectors, "RECEIVER", receiver_node_vector);
	any_map_set(parser_material_node_values, "RECEIVER", receiver_node_value);
	any_map_set(ui_nodes_custom_buttons, "broadcast_node_button", broadcast_node_button);
	any_map_set(ui_nodes_custom_buttons, "receiver_node_button", receiver_node_button);
	any_map_set(ui_nodes_selection_links, "BROADCAST", broadcast_node_selection_links);
	any_map_set(ui_nodes_selection_links, "RECEIVER", receiver_node_selection_links);
}
