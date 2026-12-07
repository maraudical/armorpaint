
#include "../global.h"

// A color socket carries no alpha, so read it from the Alpha or Opacity output of the node linked to inp
static char *merge_node_linked_alpha(ui_node_socket_t *inp) {
	ui_node_link_t *l    = parser_material_get_input_link(inp);
	ui_node_t      *from = l != NULL ? parser_material_get_node(l->from_id) : NULL;
	if (from == NULL) {
		return "1.0";
	}
	for (i32 i = 0; i < from->outputs->length; ++i) {
		ui_node_socket_t *s = from->outputs->buffer[i];
		if ((string_equals(s->name, "Alpha") || string_equals(s->name, "Opacity")) && string_equals(s->type, "VALUE")) {
			ui_node_link_t alpha = {.from_id = from->id, .from_socket = i, .to_id = l->to_id, .to_socket = l->to_socket};
			return string_copy(parser_material_write_result(&alpha));
		}
	}
	return "1.0";
}

static char *merge_node_factor(ui_node_t *node) {
	char *fac_var = string_copy(string_tmp("%s_fac", parser_material_node_name(node, NULL)));
	if (string_array_index_of(parser_material_parsed, fac_var) < 0) {
		any_array_push(parser_material_parsed, fac_var);
		char *fg_alpha = merge_node_linked_alpha(node->inputs->buffer[1]);
		char *mask     = parser_material_parse_value_input(node->inputs->buffer[2], true);
		char *opacity  = parser_material_parse_value_input(node->inputs->buffer[3], false);
		parser_material_write(parser_material_kong, string_tmp("float %s = clamp(%s * %s * %s, 0.0, 1.0);", fac_var, fg_alpha, mask, opacity));
	}
	return fac_var;
}

char *merge_node_vector(ui_node_t *node, ui_node_socket_t *socket) {
	char *bg    = parser_material_parse_vector_input(node->inputs->buffer[0]);
	char *fg    = parser_material_parse_vector_input(node->inputs->buffer[1]);
	char *fac   = merge_node_factor(node);
	char *blend = mix_color_node_blend_type(node->buttons->buffer[0]);
	return mix_color_node_blend(node, blend, bg, fg, fac);
}

char *merge_node_value(ui_node_t *node, ui_node_socket_t *socket) {
	char *bg_alpha = merge_node_linked_alpha(node->inputs->buffer[0]);
	char *fac      = merge_node_factor(node);
	return string_tmp("(%s + %s * (1.0 - %s))", fac, bg_alpha, fac);
}

void merge_node_init() {

	ui_node_t *merge_node_def = ui_node_create((ui_node_t){
	    .id      = 0,
	    .name    = _tr("Merge"),
	    .type    = "MERGE",
	    .x       = 0,
	    .y       = 0,
	    .color   = 0xff448c6d,
	    .inputs  = any_array_create_from_raw((void *[]){ui_node_socket_create((ui_node_socket_t){.id            = 0,
	                                                                                             .node_id       = 0,
	                                                                                             .name          = _tr("Background"),
	                                                                                             .type          = "RGBA",
	                                                                                             .color         = 0xffc7c729,
	                                                                                             .default_value = f32_array_create_xyzw(0.5, 0.5, 0.5, 1.0),
	                                                                                             .min           = 0.0,
	                                                                                             .max           = 1.0,
	                                                                                             .precision     = 100,
	                                                                                             .display       = 0}),
	                                                    ui_node_socket_create((ui_node_socket_t){.id            = 0,
	                                                                                             .node_id       = 0,
	                                                                                             .name          = _tr("Foreground"),
	                                                                                             .type          = "RGBA",
	                                                                                             .color         = 0xffc7c729,
	                                                                                             .default_value = f32_array_create_xyzw(1.0, 1.0, 1.0, 1.0),
	                                                                                             .min           = 0.0,
	                                                                                             .max           = 1.0,
	                                                                                             .precision     = 100,
	                                                                                             .display       = 0}),
	                                                    ui_node_socket_create((ui_node_socket_t){.id            = 0,
	                                                                                             .node_id       = 0,
	                                                                                             .name          = _tr("Mask"),
	                                                                                             .type          = "VALUE",
	                                                                                             .color         = 0xffa1a1a1,
	                                                                                             .default_value = f32_array_create_x(1.0),
	                                                                                             .min           = 0.0,
	                                                                                             .max           = 1.0,
	                                                                                             .precision     = 100,
	                                                                                             .display       = 0}),
	                                                    ui_node_socket_create((ui_node_socket_t){.id            = 0,
	                                                                                             .node_id       = 0,
	                                                                                             .name          = _tr("Opacity"),
	                                                                                             .type          = "VALUE",
	                                                                                             .color         = 0xffa1a1a1,
	                                                                                             .default_value = f32_array_create_x(1.0),
	                                                                                             .min           = 0.0,
	                                                                                             .max           = 1.0,
	                                                                                             .precision     = 100,
	                                                                                             .display       = 0})},
	                                         4),
	    .outputs = any_array_create_from_raw((void *[]){ui_node_socket_create((ui_node_socket_t){.id            = 0,
	                                                                                             .node_id       = 0,
	                                                                                             .name          = _tr("Color"),
	                                                                                             .type          = "RGBA",
	                                                                                             .color         = 0xffc7c729,
	                                                                                             .default_value = f32_array_create_xyzw(0.8, 0.8, 0.8, 1.0),
	                                                                                             .min           = 0.0,
	                                                                                             .max           = 1.0,
	                                                                                             .precision     = 100,
	                                                                                             .display       = 0}),
	                                                    ui_node_socket_create((ui_node_socket_t){.id            = 0,
	                                                                                             .node_id       = 0,
	                                                                                             .name          = _tr("Alpha"),
	                                                                                             .type          = "VALUE",
	                                                                                             .color         = 0xffa1a1a1,
	                                                                                             .default_value = f32_array_create_x(1.0),
	                                                                                             .min           = 0.0,
	                                                                                             .max           = 1.0,
	                                                                                             .precision     = 100,
	                                                                                             .display       = 0})},
	                                         2),
	    .buttons = any_array_create_from_raw((void *[]){ui_node_button_create(
	                                             (ui_node_button_t){.name          = _tr("blend_type"),
	                                                                .type          = "ENUM",
	                                                                .output        = 0,
	                                                                .default_value = f32_array_create_x(0),
	                                                                .data          = u8_array_create_from_string(mix_color_node_blend_types()),
	                                                                .min           = 0.0,
	                                                                .max           = 1.0,
	                                                                .precision     = 100,
	                                                                .height        = 0})},
	                                         1),
	    .width   = 0,
	    .flags   = 0});

	any_array_push(nodes_material_color, merge_node_def);
	any_map_set(parser_material_node_vectors, "MERGE", merge_node_vector);
	any_map_set(parser_material_node_values, "MERGE", merge_node_value);
}
