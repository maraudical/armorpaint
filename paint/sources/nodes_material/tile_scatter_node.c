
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

static char *tile_scatter_value(ui_node_t *node, i32 i) {
	return parser_material_parse_value_input(node->inputs->buffer[i], false);
}

// Inputs added after the node first shipped are missing on saved nodes, those keep the old behaviour
static char *tile_scatter_value_or(ui_node_t *node, i32 i, char *def) {
	return i < node->inputs->length ? tile_scatter_value(node, i) : def;
}

// Hex tiling after Mikkelsen, "Practical Real-Time Hex-Tiling": every hex cell gets its own random offset and rotation,
// the three cells around a point are blended by their barycentric weights. Contrast leans the blend towards the brighter
// sample so overlapping cells do not wash out into grey ghosts, Cell Size grows the hexes so fewer features get cut.
static void tiled_texture_write(ui_node_t *node, char *s, char *tex) {
	char *co       = tile_scatter_coord(node);
	char *scale    = tile_scatter_value(node, 2);
	char *rot      = tile_scatter_value(node, 3);
	char *offset   = tile_scatter_value(node, 4);
	char *blend    = tile_scatter_value(node, 5);
	char *cell     = tile_scatter_value_or(node, 6, "1.0");
	char *contrast = tile_scatter_value_or(node, 7, "0.0");
	parser_material_write(parser_material_kong, string_tmp("float2 %s_uv = %s.xy * %s;", s, co, scale));
	parser_material_write(parser_material_kong, string_tmp("float %s_cs = max(%s, 0.05) / 3.46410162;", s, cell));
	parser_material_write(parser_material_kong, string_tmp("float2 %s_st = %s_uv / %s_cs;", s, s, s));
	parser_material_write(parser_material_kong, string_tmp("float2 %s_sk = float2(%s_st.x - 0.57735027 * %s_st.y, 1.15470054 * %s_st.y);", s, s, s, s));
	parser_material_write(parser_material_kong, string_tmp("float2 %s_id = floor(%s_sk);", s, s));
	parser_material_write(parser_material_kong, string_tmp("float3 %s_t = float3(frac(%s_sk), 0.0);", s, s));
	parser_material_write(parser_material_kong, string_tmp("%s_t.z = 1.0 - %s_t.x - %s_t.y;", s, s, s));
	parser_material_write(parser_material_kong, string_tmp("float %s_s = 0.0;", s));
	parser_material_write(parser_material_kong, string_tmp("if (%s_t.z < 0.0) { %s_s = 1.0; }", s, s));
	parser_material_write(parser_material_kong, string_tmp("float %s_s2 = 2.0 * %s_s - 1.0;", s, s));
	parser_material_write(parser_material_kong, string_tmp("float3 %s_w = float3(-%s_t.z * %s_s2, %s_s - %s_t.y * %s_s2, %s_s - %s_t.x * %s_s2);", s, s, s, s, s, s,
	                                                       s, s, s));
	char *corners[3] = {"float2(%s_s, %s_s)", "float2(%s_s, 1.0 - %s_s)", "float2(1.0 - %s_s, %s_s)"};
	char *x[3];
	for (i32 i = 0; i < 3; ++i) {
		char *v    = string_copy(string_tmp("%s_v%d", s, i));
		char *line = string_copy(string_tmp("float2 %%s = %%s_id + %s;", corners[i]));
		parser_material_write(parser_material_kong, string_tmp(line, v, s, s, s));
		// Hex center in the scaled uv space, the cell turns around it
		parser_material_write(parser_material_kong, string_tmp("float2 %s_c = float2(%s.x + 0.5 * %s.y, 0.8660254 * %s.y) * %s_cs;", v, v, v, v, s));
		parser_material_write(parser_material_kong, string_tmp("float2 %s_h = tile_hash2(%s);", v, v));
		parser_material_write(parser_material_kong, string_tmp("float2 %s_o = tile_hash2(%s + float2(37.0, 17.0));", v, v));
		parser_material_write(parser_material_kong,
		                      string_tmp("float2 %s_uv = tile_rot(%s_uv - %s_c, (%s_h.x - 0.5) * 6.2831853 * %s) + %s_c + %s_o * %s;", v, s, v, v, rot, v, v, offset));
		x[i] = tile_scatter_sample(node, s, tex, string_tmp("x%d", i), string_tmp("%s_uv", v));
	}
	parser_material_write(parser_material_kong, string_tmp("float3 %s_d = float3(dot(%s.rgb, float3(0.299, 0.587, 0.114)), dot(%s.rgb, float3(0.299, 0.587, 0.114)), "
	                                                       "dot(%s.rgb, float3(0.299, 0.587, 0.114)));",
	                                                       s, x[0], x[1], x[2]));
	parser_material_write(parser_material_kong,
	                      string_tmp("%s_d = max(lerp(float3(1.0, 1.0, 1.0), %s_d, clamp(%s, 0.0, 1.0)), float3(0.001, 0.001, 0.001));", s, s, contrast));
	parser_material_write(parser_material_kong, string_tmp("float %s_k = 1.0 + clamp(%s, 0.0, 1.0) * 15.0;", s, blend));
	parser_material_write(parser_material_kong,
	                      string_tmp("%s_w = %s_d * float3(pow(%s_w.x, %s_k), pow(%s_w.y, %s_k), pow(%s_w.z, %s_k));", s, s, s, s, s, s, s, s));
	parser_material_write(parser_material_kong, string_tmp("%s_w = %s_w / max(%s_w.x + %s_w.y + %s_w.z, 0.0001);", s, s, s, s, s));
	parser_material_write(parser_material_kong, string_tmp("float4 %s = %s * %s_w.x + %s * %s_w.y + %s * %s_w.z;", s, x[0], s, x[1], s, x[2], s));
}

// One stamp per grid cell at most, kept with the given density; the 3x3 cells around a point are checked so stamps can
// cross into their neighbours, later cells are drawn over earlier ones
static void scatter_texture_write(ui_node_t *node, char *s, char *tex) {
	char *co       = tile_scatter_coord(node);
	char *scale    = tile_scatter_value(node, 2);
	char *density  = tile_scatter_value(node, 3);
	char *size     = tile_scatter_value(node, 4);
	char *size_rnd = tile_scatter_value(node, 5);
	char *rot_rnd  = tile_scatter_value(node, 6);
	char *pos_rnd  = tile_scatter_value(node, 7);
	parser_material_write(parser_material_kong, string_tmp("float2 %s_uv = %s.xy * %s;", s, co, scale));
	parser_material_write(parser_material_kong, string_tmp("float2 %s_cell = floor(%s_uv);", s, s));
	parser_material_write(parser_material_kong, string_tmp("float4 %s = float4(0.0, 0.0, 0.0, 0.0);", s));
	parser_material_write(parser_material_kong, string_tmp("for (int %s_j = -1; %s_j <= 1; %s_j += 1) {", s, s, s));
	parser_material_write(parser_material_kong, string_tmp("for (int %s_i = -1; %s_i <= 1; %s_i += 1) {", s, s, s));
	parser_material_write(parser_material_kong, string_tmp("float2 %s_c = %s_cell + float2(float(%s_i), float(%s_j));", s, s, s, s));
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
	else {
		node_shader_context_add_elem(parser_material_kong->context, "tex", "short2norm");
		parser_material_write(parser_material_kong, string_tmp("float2 %s_tc = tex_coord;", s));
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
	                                                 tile_scatter_socket(_tr("Scale"), "VALUE", 4.0, 0.1, 32.0),
	                                                 tile_scatter_socket(_tr("Random Rotation"), "VALUE", 0.25, 0.0, 1.0),
	                                                 tile_scatter_socket(_tr("Random Offset"), "VALUE", 1.0, 0.0, 1.0),
	                                                 tile_scatter_socket(_tr("Blend"), "VALUE", 0.5, 0.0, 1.0),
	                                                 tile_scatter_socket(_tr("Cell Size"), "VALUE", 1.0, 0.25, 4.0),
	                                                 tile_scatter_socket(_tr("Contrast"), "VALUE", 0.6, 0.0, 1.0),
	                                             },
	                                             8));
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
