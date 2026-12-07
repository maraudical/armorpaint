
#include "../global.h"

#define BAKE_POINT_NODE_BUTTON_ENABLED 0

static i32        bake_point_node_rebake = -1;
static ui_node_t *bake_point_node_baking = NULL;

static bool bake_point_node_enabled(ui_node_t *node) {
	return node->buttons->buffer[BAKE_POINT_NODE_BUTTON_ENABLED]->default_value->buffer[0] != 0;
}

static gpu_texture_t *bake_point_node_image(ui_node_t *node) {
	return g_context->node_previews != NULL ? any_map_get(g_context->node_previews, make_material_node_preview_id(node, NULL)) : NULL;
}

// The tree behind an enabled bake point is left out of the shader, its baked texture is sampled instead
static bool bake_point_node_live(ui_node_t *node) {
	return !bake_point_node_enabled(node) || bake_point_node_baking == node || bake_point_node_image(node) == NULL;
}

static char *bake_point_node_sample(ui_node_t *node) {
	char *tex_name = string_tmp("texbake_%s", make_material_node_preview_id(node, NULL));
	node_shader_add_texture(parser_material_kong, tex_name, string_tmp("_%s", tex_name));
	char *store = parser_material_store_var_name(node);
	char *key   = string_tmp("%s_bake", store);
	if (string_array_index_of(parser_material_parsed, key) < 0) {
		any_array_push(parser_material_parsed, key);
		parser_material_write(parser_material_kong, string_tmp("float3 %s_res = sample(%s, sampler_linear, %s).rgb;", store, tex_name,
		                                                       parser_material_atlas_uv ? "tex_coord_atlas" : "tex_coord"));
	}
	return string_tmp("%s_res", store);
}

char *bake_point_node_vector(ui_node_t *node, ui_node_socket_t *socket) {
	if (bake_point_node_live(node)) {
		return parser_material_parse_vector_input(node->inputs->buffer[0]);
	}
	return bake_point_node_sample(node);
}

char *bake_point_node_value(ui_node_t *node, ui_node_socket_t *socket) {
	if (bake_point_node_live(node)) {
		return parser_material_parse_value_input(node->inputs->buffer[0], false);
	}
	return string_tmp("%s.x", bake_point_node_sample(node));
}

// Renders the input once, later passes keep the texture until the node asks for a rebake
void bake_point_node_bake(ui_node_t *node, ui_node_canvas_t *group, ui_node_t_array_t *parents, char *id) {
	if (!bake_point_node_enabled(node)) {
		return; // Left out of the used previews, so the old bake is dropped
	}
	i32            res_x = config_get_texture_res_x();
	i32            res_y = config_get_texture_res_y();
	gpu_texture_t *old   = g_context->node_previews != NULL ? any_map_get(g_context->node_previews, id) : NULL;
	bool           fresh = old == NULL || old->width != res_x || old->height != res_y || old->format != GPU_TEXTURE_FORMAT_RGBA64;
	gpu_texture_t *image = make_material_node_preview_target(id, res_x, res_y, GPU_TEXTURE_FORMAT_RGBA64);
	if (!fresh && bake_point_node_rebake != node->id) {
		return;
	}
	bake_point_node_rebake = -1;
	bake_point_node_baking = node;
	util_render_make_node_bake(node, image, group, parents);
	bake_point_node_baking = NULL;
}

static void bake_point_node_context_menu(ui_node_t *node) {
	gpu_texture_t *img     = bake_point_node_enabled(node) ? bake_point_node_image(node) : NULL;
	bool           enabled = g_ui->enabled;
	g_ui->enabled          = img != NULL;
	if (ui_menu_button(tr("Save Image"), "", ICON_EXPORT)) {
		ui_nodes_save_image(img, node->name);
	}
	g_ui->enabled = enabled;
}

void bake_point_node_button(i32 node_id) {
	ui_node_t *node = ui_get_node(ui_nodes_get_canvas(true)->nodes, node_id);
	if (ui_button(tr("Bake"), UI_ALIGN_CENTER, "")) {
		ui_nodes_push_undo(NULL);
		node->buttons->buffer[BAKE_POINT_NODE_BUTTON_ENABLED]->default_value->buffer[0] = 1;
		bake_point_node_rebake                                                          = node->id;
		ui_nodes_canvas_changed();
		ui_nodes_hwnd->redraws = 2;
	}
}

void bake_point_node_init() {

	ui_node_t *bake_point_node_def = ui_node_create((ui_node_t){
	    .id      = 0,
	    .name    = _tr("Bake Point"),
	    .type    = "BAKE_POINT",
	    .x       = 0,
	    .y       = 0,
	    .color   = 0xff62676d,
	    .inputs  = any_array_create_from_raw((void *[]){ui_node_socket_create(
	                                             (ui_node_socket_t){.id            = 0,
	                                                                .node_id       = 0,
	                                                                .name          = _tr("Color"),
	                                                                .type          = "RGBA",
	                                                                .color         = 0xffc7c729,
	                                                                .default_value = f32_array_create_xyzw(0.8, 0.8, 0.8, 1.0),
	                                                                .min           = 0.0,
	                                                                .max           = 1.0,
	                                                                .precision     = 100,
	                                                                .display       = 0})},
	                                         1),
	    .outputs = any_array_create_from_raw((void *[]){ui_node_socket_create((ui_node_socket_t){.id            = 0,
	                                                                                             .node_id       = 0,
	                                                                                             .name          = _tr("Color"),
	                                                                                             .type          = "RGBA",
	                                                                                             .color         = 0xffc7c729,
	                                                                                             .default_value = f32_array_create_xyzw(0.8, 0.8, 0.8, 1.0),
	                                                                                             .min           = 0.0,
	                                                                                             .max           = 1.0,
	                                                                                             .precision     = 100,
	                                                                                             .display       = 0})},
	                                         1),
	    .buttons = any_array_create_from_raw((void *[]){ui_node_button_create((ui_node_button_t){.name          = _tr("Enabled"),
	                                                                                             .type          = "BOOL",
	                                                                                             .output        = -1,
	                                                                                             .default_value = f32_array_create_x(1),
	                                                                                             .data          = NULL,
	                                                                                             .min           = 0.0,
	                                                                                             .max           = 1.0,
	                                                                                             .precision     = 100,
	                                                                                             .height        = 0}),
	                                                    ui_node_button_create((ui_node_button_t){.name          = "bake_point_node_button",
	                                                                                             .type          = "CUSTOM",
	                                                                                             .output        = -1,
	                                                                                             .default_value = f32_array_create_x(0),
	                                                                                             .data          = NULL,
	                                                                                             .min           = 0.0,
	                                                                                             .max           = 1.0,
	                                                                                             .precision     = 100,
	                                                                                             .height        = 1})},
	                                         2),
	    .width   = 0,
	    .flags   = 0});

	any_array_push(nodes_material_utilities, bake_point_node_def);
	any_map_set(parser_material_node_vectors, "BAKE_POINT", bake_point_node_vector);
	any_map_set(parser_material_node_values, "BAKE_POINT", bake_point_node_value);
	any_map_set(ui_nodes_custom_buttons, "bake_point_node_button", bake_point_node_button);
	any_map_set(ui_nodes_context_menus, "BAKE_POINT", bake_point_node_context_menu);
}
