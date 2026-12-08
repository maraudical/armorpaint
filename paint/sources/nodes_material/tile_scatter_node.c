
#include "../global.h"

// Tiled Texture and Scatter Texture sample their input many times at their own coordinates. A material graph is one shader
// pass, so a linked Image Texture is read from its image directly; any other input graph is written again for every sample
// under its own variable names, with tex_coord moved to the sample's coordinate while it runs.

char *str_tex_tile_scatter = "\
float2 tile_hash2(float2 p) { \
	return frac(sin(float2(dot(p, float2(127.1, 311.7)), dot(p, float2(269.5, 183.3)))) * 43758.5453); \
} \
float2 tile_rot(float2 p, float a) { \
	return float2(p.x * cos(a) - p.y * sin(a), p.x * sin(a) + p.y * cos(a)); \
} \
";

// The image node linked to the Image input, NULL when the input is not an Image Texture
static ui_node_t *tile_scatter_image_node(ui_node_t *node) {
	ui_node_link_t *l    = parser_material_get_input_link(node->inputs->buffer[0]);
	ui_node_t      *from = l != NULL ? parser_material_get_node(l->from_id) : NULL;
	return from != NULL && string_equals(from->type, "TEX_IMAGE") ? from : NULL;
}

// Mesh UVs unless a vector is linked
static char *tile_scatter_coord(ui_node_t *node) {
	if (parser_material_get_input_link(node->inputs->buffer[1]) != NULL) {
		return parser_material_parse_vector_input(node->inputs->buffer[1]);
	}
	node_shader_context_add_elem(parser_material_kong->context, "tex", "short2norm");
	return "float3(tex_coord.x, tex_coord.y, 0.0)";
}

// Binds the image of the linked Image Texture node, NULL when it has no image
static char *tile_scatter_bind(ui_node_t *node, char *store) {
	ui_node_t  *img      = tile_scatter_image_node(node);
	char       *tex_name = string_copy(string_tmp("%s_tex", store));
	bind_tex_t *tex      = parser_material_make_texture(img, tex_name);
	if (tex == NULL) {
		return NULL;
	}
	any_array_push(parser_material_con->data->bind_textures, tex);
	node_shader_add_texture(parser_material_kong, tex_name, NULL);
	return tex_name;
}

// Same color space handling as the Image Texture node
static void tile_scatter_color_space(ui_node_t *node, char *col) {
	ui_node_t *img = tile_scatter_image_node(node);
	if (img == NULL || !parser_material_transform_color_space) {
		return;
	}
	i32 color_space = img->buttons->buffer[1]->default_value->buffer[0];
	if (color_space == COLOR_SPACE_LINEAR && parser_material_parsing_basecolor) {
		parser_material_write(parser_material_kong, string_tmp("%s.rgb = pow(%s.rgb, float3(2.2, 2.2, 2.2));", col, col));
	}
	else if (color_space == COLOR_SPACE_SRGB && !parser_material_parsing_basecolor) {
		parser_material_write(parser_material_kong, string_tmp("%s.rgb = pow(%s.rgb, float3(1.0 / 2.2, 1.0 / 2.2, 1.0 / 2.2));", col, col));
	}
	else if (color_space == COLOR_SPACE_DIRECTX_NORMAL_MAP) {
		parser_material_write(parser_material_kong, string_tmp("%s.y = 1.0 - %s.y;", col, col));
	}
}

// The input's alpha: the linked output itself when it is a value, else the linked node's Alpha output, else the brightest channel
static char *tile_scatter_input_alpha(ui_node_t *node, char *col) {
	ui_node_link_t *l    = parser_material_get_input_link(node->inputs->buffer[0]);
	ui_node_t      *from = l != NULL ? parser_material_get_node(l->from_id) : NULL;
	if (from == NULL) {
		return "1.0";
	}
	if (string_equals(from->outputs->buffer[l->from_socket]->type, "VALUE")) {
		return string_tmp("%s.x", col);
	}
	for (i32 i = 0; i < from->outputs->length; ++i) {
		ui_node_socket_t *out = from->outputs->buffer[i];
		if (string_equals(out->name, "Alpha") && string_equals(out->type, "VALUE")) {
			ui_node_link_t alpha = {.id = l->id, .from_id = from->id, .from_socket = i, .to_id = l->to_id, .to_socket = l->to_socket};
			return parser_material_write_result(&alpha);
		}
	}
	return string_tmp("max(max(%s.x, %s.y), %s.z)", col, col, col);
}

// Writes the input at the given coordinate into "<s>_<tag>" and returns that float4, tex is NULL for a procedural input
static char *tile_scatter_sample(ui_node_t *node, char *s, char *tex, char *tag, char *uv) {
	tag     = string_copy(tag);
	uv      = string_copy(uv);
	char *v = string_copy(string_tmp("%s_%s", s, tag));
	if (tex != NULL) {
		parser_material_write(parser_material_kong, string_tmp("float4 %s = sample_lod(%s, sampler_linear, %s, 0.0);", v, tex, uv));
		return v;
	}
	char *suffix                = parser_material_name_suffix;
	parser_material_name_suffix = string_copy(string_tmp("%s_%s", suffix, tag));
	parser_material_write(parser_material_kong, string_tmp("tex_coord = %s;", uv));
	char *col   = string_copy(parser_material_parse_vector_input(node->inputs->buffer[0]));
	char *alpha = string_copy(tile_scatter_input_alpha(node, col));
	parser_material_write(parser_material_kong, string_tmp("float4 %s = float4(%s, %s);", v, col, alpha));
	parser_material_write(parser_material_kong, string_tmp("tex_coord = %s_tc;", s));
	parser_material_name_suffix = suffix;
	return v;
}

// An input by name, NULL on nodes saved with an older socket list
static ui_node_socket_t *tile_scatter_input(ui_node_t *node, char *name) {
	for (i32 i = 0; i < node->inputs->length; ++i) {
		ui_node_socket_t *inp = node->inputs->buffer[i];
		if (string_equals(inp->name, name) || string_equals(inp->name, _tr(name))) {
			return inp;
		}
	}
	return NULL;
}

#define TILE_CELL_VALUES 5 // Density, size, size random, rotation, position

// Unlinked inputs are constants. A linked input is written again inside the cell loop with tex_coord at the cell's
// center, so every copy reads one value for all its pixels instead of being cut where the value changes.
// Position based textures read the same coordinate there, their own position is the pixel's.
static void tile_cell_values_write(ui_node_socket_t **inputs, char **defs, char **values, char *s, bool in_loop) {
	bool any = false;
	for (i32 i = 0; i < TILE_CELL_VALUES; ++i) {
		bool linked = inputs[i] != NULL && parser_material_get_input_link(inputs[i]) != NULL;
		if (!in_loop) {
			values[i] = inputs[i] == NULL ? defs[i] : linked ? NULL : string_copy(parser_material_parse_value_input(inputs[i], false));
		}
		any = any || linked;
	}
	if (!in_loop || !any) {
		return;
	}
	parser_material_write(parser_material_kong, string_tmp("tex_coord = (%s_c + float2(0.5, 0.5)) / %s_sc;", s, s));
	char *suffix                    = parser_material_name_suffix;
	char *override                  = parser_material_coord_override;
	parser_material_coord_override  = "float3(tex_coord.x, tex_coord.y, 0.0)";
	for (i32 i = 0; i < TILE_CELL_VALUES; ++i) {
		if (values[i] != NULL) {
			continue;
		}
		parser_material_name_suffix = string_copy(string_tmp("%s_cv%d", suffix, i));
		char *v                     = string_copy(string_tmp("%s_cv%d", s, i));
		parser_material_write(parser_material_kong, string_tmp("float %s = %s;", v, parser_material_parse_value_input(inputs[i], false)));
		values[i] = v;
	}
	parser_material_name_suffix    = suffix;
	parser_material_coord_override = override;
	parser_material_write(parser_material_kong, string_tmp("tex_coord = %s_tc;", s));
}

// One copy of the input per grid cell, moved, turned and sized by the cell's own random values. The 3x3 cells around a
// point are checked so copies can cross into their neighbours, later cells are drawn over earlier ones. A NULL density
// input keeps every cell.
static void tile_grid_write(ui_node_t *node, char *s, char *tex, ui_node_socket_t *scale, char *scale_def, ui_node_socket_t **inputs, char **defs) {
	char *co = tile_scatter_coord(node);
	node_shader_context_add_elem(parser_material_kong->context, "tex", "short2norm");
	parser_material_write(parser_material_kong, string_tmp("float2 %s_tc = tex_coord;", s));
	parser_material_write(parser_material_kong,
	                      string_tmp("float %s_sc = %s;", s, scale != NULL ? parser_material_parse_value_input(scale, false) : scale_def));
	parser_material_write(parser_material_kong, string_tmp("float2 %s_uv = %s.xy * %s_sc;", s, co, s));
	char *values[TILE_CELL_VALUES];
	tile_cell_values_write(inputs, defs, values, s, false);
	parser_material_write(parser_material_kong, string_tmp("float2 %s_cell = floor(%s_uv);", s, s));
	parser_material_write(parser_material_kong, string_tmp("float4 %s = float4(0.0, 0.0, 0.0, 0.0);", s));
	parser_material_write(parser_material_kong, string_tmp("for (int %s_j = -1; %s_j <= 1; %s_j += 1) {", s, s, s));
	parser_material_write(parser_material_kong, string_tmp("for (int %s_i = -1; %s_i <= 1; %s_i += 1) {", s, s, s));
	parser_material_write(parser_material_kong, string_tmp("float2 %s_c = %s_cell + float2(float(%s_i), float(%s_j));", s, s, s, s));
	tile_cell_values_write(inputs, defs, values, s, true);
	char *density = values[0], *size = values[1], *size_rnd = values[2], *rot_rnd = values[3], *pos_rnd = values[4];
	parser_material_write(parser_material_kong, string_tmp("float2 %s_h1 = tile_hash2(%s_c);", s, s));
	parser_material_write(parser_material_kong, string_tmp("float2 %s_h2 = tile_hash2(%s_c + float2(17.0, 59.0));", s, s));
	parser_material_write(parser_material_kong, string_tmp("float2 %s_h3 = tile_hash2(%s_c + float2(83.0, 23.0));", s, s));
	parser_material_write(parser_material_kong, string_tmp("if (%s_h1.x < %s) {", s, density));
	parser_material_write(parser_material_kong,
	                      string_tmp("float2 %s_p = %s_c + float2(0.5, 0.5) + (float2(%s_h1.y, %s_h2.x) - float2(0.5, 0.5)) * clamp(%s, 0.0, 1.0);", s, s, s, s,
	                                 pos_rnd));
	parser_material_write(parser_material_kong, string_tmp("float %s_z = max(%s * (1.0 - clamp(%s, 0.0, 1.0) * %s_h2.y), 0.001);", s, size, size_rnd, s));
	parser_material_write(parser_material_kong, string_tmp("float %s_a = (%s_h3.x - 0.5) * 6.2831853 * %s;", s, s, rot_rnd));
	parser_material_write(parser_material_kong, string_tmp("float2 %s_l = tile_rot(%s_uv - %s_p, -%s_a) / %s_z + float2(0.5, 0.5);", s, s, s, s, s));
	parser_material_write(parser_material_kong, string_tmp("if (%s_l.x >= 0.0 && %s_l.y >= 0.0 && %s_l.x <= 1.0 && %s_l.y <= 1.0) {", s, s, s, s));
	tile_scatter_sample(node, s, tex, "x", string_tmp("%s_l", s));
	parser_material_write(parser_material_kong, string_tmp("%s.rgb = %s_x.rgb * %s_x.a + %s.rgb * (1.0 - %s_x.a);", s, s, s, s, s));
	parser_material_write(parser_material_kong, string_tmp("%s.a = %s_x.a + %s.a * (1.0 - %s_x.a);", s, s, s, s));
	parser_material_write(parser_material_kong, "}");
	parser_material_write(parser_material_kong, "}");
	parser_material_write(parser_material_kong, "}");
	parser_material_write(parser_material_kong, "}");
}

// Every cell holds a whole copy, turned around its own center
static void tiled_texture_write(ui_node_t *node, char *s, char *tex) {
	ui_node_socket_t *inputs[TILE_CELL_VALUES] = {NULL, tile_scatter_input(node, "Size"), tile_scatter_input(node, "Size Random"),
	                                              tile_scatter_input(node, "Random Rotation"), tile_scatter_input(node, "Random Offset")};
	char             *defs[TILE_CELL_VALUES]   = {"2.0", "1.0", "0.0", "0.0", "0.0"};
	tile_grid_write(node, s, tex, tile_scatter_input(node, "Scale"), "4.0", inputs, defs);
}

// Cells are kept with the given density
static void scatter_texture_write(ui_node_t *node, char *s, char *tex) {
	ui_node_socket_t **in                        = (ui_node_socket_t **)node->inputs->buffer;
	ui_node_socket_t  *inputs[TILE_CELL_VALUES] = {in[3], in[4], in[5], in[6], in[7]};
	char              *defs[TILE_CELL_VALUES]   = {"0.7", "0.8", "0.3", "1.0", "0.5"};
	tile_grid_write(node, s, tex, in[2], "6.0", inputs, defs);
}

// Writes the node's samples once, both outputs read the result
static char *tile_scatter_result(ui_node_t *node) {
	char *s    = string_copy(parser_material_store_var_name(node));
	char *done = string_copy(string_tmp("%s_done", s));
	if (string_array_index_of(parser_material_parsed, done) >= 0) {
		return s;
	}
	any_array_push(parser_material_parsed, done);
	node_shader_add_function(parser_material_kong, str_tex_tile_scatter);
	char *tex = NULL;
	if (tile_scatter_image_node(node) != NULL) {
		tex = tile_scatter_bind(node, s);
		if (tex == NULL) {
			parser_material_write(parser_material_kong, string_tmp("float4 %s = float4(1.0, 0.0, 1.0, 1.0);", s)); // Pink like a missing image
			return s;
		}
	}
	if (string_equals(node->type, "TEX_TILED")) {
		tiled_texture_write(node, s, tex);
	}
	else {
		scatter_texture_write(node, s, tex);
	}
	tile_scatter_color_space(node, s);
	return s;
}

char *tile_scatter_node_vector(ui_node_t *node, ui_node_socket_t *socket) {
	return string_tmp("%s.rgb", tile_scatter_result(node));
}

char *tile_scatter_node_value(ui_node_t *node, ui_node_socket_t *socket) {
	return string_tmp("%s.a", tile_scatter_result(node));
}

static ui_node_socket_t *tile_scatter_socket(char *name, char *type, f32 value, f32 min, f32 max) {
	bool rgba = string_equals(type, "RGBA");
	bool vec  = string_equals(type, "VECTOR");
	return ui_node_socket_create((ui_node_socket_t){.id            = 0,
	                                                .node_id       = 0,
	                                                .name          = name,
	                                                .type          = type,
	                                                .color         = rgba ? 0xffc7c729 : vec ? 0xff6363c7 : 0xffa1a1a1,
	                                                .default_value = rgba  ? f32_array_create_xyzw(0.8, 0.8, 0.8, 1.0)
	                                                                 : vec ? f32_array_create_xyz(0.0, 0.0, 0.0)
	                                                                       : f32_array_create_x(value),
	                                                .min           = min,
	                                                .max           = max,
	                                                .precision     = 100,
	                                                .display       = 0});
}

static ui_node_t *tile_scatter_node_def(char *name, char *type, ui_node_socket_t_array_t *inputs) {
	return ui_node_create((ui_node_t){.id      = 0,
	                                  .name    = name,
	                                  .type    = type,
	                                  .x       = 0,
	                                  .y       = 0,
	                                  .color   = 0xff4982a0,
	                                  .inputs  = inputs,
	                                  .outputs = any_array_create_from_raw(
	                                      (void *[]){
	                                          tile_scatter_socket(_tr("Color"), "RGBA", 0.0, 0.0, 1.0),
	                                          tile_scatter_socket(_tr("Alpha"), "VALUE", 1.0, 0.0, 1.0),
	                                      },
	                                      2),
	                                  .buttons = any_array_create_from_raw((void *[]){}, 0),
	                                  .width   = 0,
	                                  .flags   = 0});
}

void tile_scatter_node_init() {
	ui_node_t *tiled = tile_scatter_node_def(_tr("Tiled Texture"), "TEX_TILED",
	                                         any_array_create_from_raw(
	                                             (void *[]){
	                                                 tile_scatter_socket(_tr("Image"), "RGBA", 0.0, 0.0, 1.0),
	                                                 tile_scatter_socket(_tr("Vector"), "VECTOR", 0.0, 0.0, 1.0),
	                                                 tile_scatter_socket(_tr("Scale"), "VALUE", 4.0, 1.0, 32.0),
	                                                 tile_scatter_socket(_tr("Random Rotation"), "VALUE", 0.25, 0.0, 1.0),
	                                                 tile_scatter_socket(_tr("Random Offset"), "VALUE", 0.0, 0.0, 1.0),
	                                                 tile_scatter_socket(_tr("Size"), "VALUE", 1.0, 0.0, 2.0),
	                                                 tile_scatter_socket(_tr("Size Random"), "VALUE", 0.0, 0.0, 1.0),
	                                             },
	                                             7));
	ui_node_t *scatter = tile_scatter_node_def(_tr("Scatter Texture"), "TEX_SCATTER",
	                                           any_array_create_from_raw(
	                                               (void *[]){
	                                                   tile_scatter_socket(_tr("Image"), "RGBA", 0.0, 0.0, 1.0),
	                                                   tile_scatter_socket(_tr("Vector"), "VECTOR", 0.0, 0.0, 1.0),
	                                                   tile_scatter_socket(_tr("Scale"), "VALUE", 6.0, 1.0, 64.0),
	                                                   tile_scatter_socket(_tr("Density"), "VALUE", 0.7, 0.0, 1.0),
	                                                   tile_scatter_socket(_tr("Size"), "VALUE", 0.8, 0.0, 1.0),
	                                                   tile_scatter_socket(_tr("Size Random"), "VALUE", 0.3, 0.0, 1.0),
	                                                   tile_scatter_socket(_tr("Rotation Random"), "VALUE", 1.0, 0.0, 1.0),
	                                                   tile_scatter_socket(_tr("Position Random"), "VALUE", 0.5, 0.0, 1.0),
	                                               },
	                                               8));

	any_array_push(nodes_material_texture, tiled);
	any_array_push(nodes_material_texture, scatter);
	any_map_set(parser_material_node_vectors, "TEX_TILED", tile_scatter_node_vector);
	any_map_set(parser_material_node_values, "TEX_TILED", tile_scatter_node_value);
	any_map_set(parser_material_node_vectors, "TEX_SCATTER", tile_scatter_node_vector);
	any_map_set(parser_material_node_values, "TEX_SCATTER", tile_scatter_node_value);
}
