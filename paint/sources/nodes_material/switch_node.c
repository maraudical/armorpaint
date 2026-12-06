
#include "../global.h"

#define SWITCH_NODE_BUTTON_TYPE  0
#define SWITCH_NODE_BUTTON_INDEX 1
#define SWITCH_NODE_INPUTS       4

static char *switch_node_types[] = {"RGBA", "VECTOR", "VALUE"};

static char *switch_node_type(ui_node_t *node) {
	i32 t = (i32)node->buttons->buffer[SWITCH_NODE_BUTTON_TYPE]->default_value->buffer[0];
	if (t < 0 || t > 2) {
		t = 0;
	}
	return switch_node_types[t];
}

static i32 switch_node_index(ui_node_t *node) {
	i32 i = (i32)node->buttons->buffer[SWITCH_NODE_BUTTON_INDEX]->default_value->buffer[0];
	if (i >= node->inputs->length) {
		i = node->inputs->length - 1;
	}
	if (i < 0) {
		i = 0;
	}
	return i;
}

char *switch_node_vector(ui_node_t *node, ui_node_socket_t *socket) {
	if (node->inputs->length == 0) {
		return "float3(0.0, 0.0, 0.0)";
	}
	return parser_material_parse_vector_input(node->inputs->buffer[switch_node_index(node)]);
}

char *switch_node_value(ui_node_t *node, ui_node_socket_t *socket) {
	if (node->inputs->length == 0) {
		return "0.0";
	}
	return parser_material_parse_value_input(node->inputs->buffer[switch_node_index(node)], false);
}

static string_array_t *switch_node_input_names(ui_node_socket_t_array_t *inputs) {
	string_array_t *names = string_array_create(0);
	for (i32 i = 0; i < inputs->length; ++i) {
		string_array_push(names, inputs->buffer[i]->name);
	}
	return names;
}

static bool switch_node_sync(ui_node_t *node) {
	bool  changed = false;
	char *type    = switch_node_type(node);
	for (i32 i = 0; i < node->outputs->length; ++i) {
		changed |= ui_nodes_set_socket_type(node->outputs->buffer[i], type);
	}
	for (i32 i = 0; i < node->inputs->length; ++i) {
		changed |= ui_nodes_set_socket_type(node->inputs->buffer[i], type);
	}
	changed |= ui_nodes_enum_update(node->buttons->buffer[SWITCH_NODE_BUTTON_INDEX], switch_node_input_names(node->inputs));
	return changed;
}

static void switch_node_socket_changed(ui_node_t *node, ui_node_socket_t *socket, i32 from, i32 to) {
	// A Type picked in an input's Edit box applies to the whole node
	if (socket != NULL && !string_equals(socket->type, switch_node_type(node))) {
		for (i32 t = 0; t < 3; ++t) {
			if (string_equals(socket->type, switch_node_types[t])) {
				node->buttons->buffer[SWITCH_NODE_BUTTON_TYPE]->default_value->buffer[0] = t;
			}
		}
	}
	switch_node_sync(node);
	ui_nodes_canvas_changed();
}

static char *switch_node_input_name(ui_node_t *node) {
	for (i32 n = node->inputs->length + 1; n < 999; ++n) {
		char *name  = string("%s %d", tr("Input"), n);
		bool  taken = false;
		for (i32 i = 0; i < node->inputs->length; ++i) {
			if (string_equals(node->inputs->buffer[i]->name, name)) {
				taken = true;
				break;
			}
		}
		if (!taken) {
			return name;
		}
	}
	return string_copy(tr("Input"));
}

void switch_node_add_button(i32 node_id) {
	ui_node_canvas_t *canvas = ui_nodes_get_canvas(true);
	ui_node_t        *node   = ui_get_node(canvas->nodes, node_id);
	if (switch_node_sync(node)) {
		ui_nodes_canvas_changed();
		ui_nodes_hwnd->redraws = 2;
	}
	if (ui_icon_button(tr("Add"), ICON_PLUS, UI_ALIGN_CENTER)) {
		ui_nodes_push_undo(NULL);
		char *name = switch_node_input_name(node);
		any_array_push(node->inputs, nodes_material_create_socket(ui_nodes_get_nodes(), node, name, switch_node_type(node), canvas, 0.0, 1.0, NULL));
		switch_node_sync(node);
		ui_nodes_canvas_changed();
		ui_nodes_hwnd->redraws = 2;
	}
}

static ui_node_socket_t *switch_node_socket(char *name, char *type) {
	return ui_node_socket_create((ui_node_socket_t){.id            = 0,
	                                                .node_id       = 0,
	                                                .name          = name,
	                                                .type          = type,
	                                                .color         = nodes_material_get_socket_color(type),
	                                                .default_value = nodes_material_get_socket_default_value(type),
	                                                .min           = 0.0,
	                                                .max           = 1.0,
	                                                .precision     = 100,
	                                                .display       = 0});
}

void switch_node_init() {

	char *type_data = string_tmp("%s\n%s\n%s", _tr("Color"), _tr("Vector"), _tr("Value"));

	ui_node_socket_t_array_t *inputs = any_array_create_from_raw((void *[]){}, 0);
	for (i32 i = 0; i < SWITCH_NODE_INPUTS; ++i) {
		any_array_push(inputs, switch_node_socket(string("%s %d", _tr("Input"), i + 1), "RGBA"));
	}

	ui_node_t *switch_node_def = ui_node_create((
	    ui_node_t){.id      = 0,
	               .name    = _tr("Switch"),
	               .type    = "SWITCH",
	               .x       = 0,
	               .y       = 0,
	               .color   = 0xff62676d,
	               .inputs  = inputs,
	               .outputs = any_array_create_from_raw(
	                   (void *[]){
	                       switch_node_socket(_tr("Output"), "RGBA"),
	                   },
	                   1),
	               .buttons = any_array_create_from_raw(
	                   (void *[]){
	                       ui_node_button_create((ui_node_button_t){.name          = _tr("Type"),
	                                                                .type          = "ENUM",
	                                                                .output        = -1,
	                                                                .default_value = f32_array_create_x(0),
	                                                                .data          = u8_array_create_from_string(type_data),
	                                                                .min           = 0.0,
	                                                                .max           = 1.0,
	                                                                .precision     = 100,
	                                                                .height        = 0}),
	                       ui_node_button_create((ui_node_button_t){.name          = _tr("Index"),
	                                                                .type          = "ENUM",
	                                                                .output        = -1,
	                                                                .default_value = f32_array_create_x(0),
	                                                                .data          = ui_nodes_enum_data(switch_node_input_names(inputs)),
	                                                                .min           = 0.0,
	                                                                .max           = 1.0,
	                                                                .precision     = 100,
	                                                                .height        = 0}),
	                       ui_node_button_create((ui_node_button_t){.name          = "switch_node_add_button",
	                                                                .type          = "CUSTOM",
	                                                                .output        = -1,
	                                                                .default_value = f32_array_create_x(0),
	                                                                .data          = NULL,
	                                                                .min           = 0.0,
	                                                                .max           = 1.0,
	                                                                .precision     = 100,
	                                                                .height        = 1}),
	                   },
	                   3),
	               .width = 0,
	               .flags = 0});

	any_array_push(nodes_material_utilities, switch_node_def);
	any_map_set(parser_material_node_vectors, "SWITCH", switch_node_vector);
	any_map_set(parser_material_node_values, "SWITCH", switch_node_value);
	any_map_set(ui_nodes_custom_buttons, "switch_node_add_button", switch_node_add_button);
	ui_nodes_register_socket_menu("SWITCH", (ui_nodes_socket_menu_t){.inputs = true, .changed = switch_node_socket_changed});
}
