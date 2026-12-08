
#include "../global.h"

// Signed distance shapes, negative inside. p is in [-1, 1] across one tile, r is the shape radius.
// Polygon, star and cross follow Inigo Quilez's 2D distance functions.
char *str_tex_shape = "\
float tex_shape_sdf(float2 p, float type, float r, float sides, float inner) { \
	float pi = 3.14159265; \
	float d = 0.0; \
	if (type < 0.5) { \
		d = length(p) - r; \
	} \
	else if (type < 2.5) { \
		float rr = 0.0; \
		if (type > 1.5) { rr = r * clamp(inner, 0.0, 1.0); } \
		float2 q = abs(p) - float2(r - rr, r - rr); \
		d = length(max(q, float2(0.0, 0.0))) + min(max(q.x, q.y), 0.0) - rr; \
	} \
	else if (type < 3.5) { \
		float ri = r * clamp(inner, 0.0, 0.99); \
		d = abs(length(p) - (r + ri) * 0.5) - (r - ri) * 0.5; \
	} \
	else if (type < 5.5) { \
		float n = max(floor(sides + 0.5), 3.0); \
		float m = 2.0; \
		if (type > 4.5) { m = lerp(n, 2.0, clamp(inner, 0.0, 1.0)); } \
		float an = pi / n; \
		float en = pi / m; \
		float2 acs = float2(cos(an), sin(an)); \
		float2 ecs = float2(cos(en), sin(en)); \
		float a = atan2(p.x, p.y); \
		float bn = a - 2.0 * an * floor(a / (2.0 * an)) - an; \
		float2 q = length(p) * float2(cos(bn), abs(sin(bn))); \
		q = q - r * acs; \
		q = q + ecs * clamp(-dot(q, ecs), 0.0, r * acs.y / ecs.y); \
		d = length(q) * sign(q.x); \
	} \
	else { \
		float2 b = float2(r, r * max(clamp(inner, 0.0, 1.0), 0.02)); \
		float2 q = abs(p); \
		if (q.y > q.x) { q = float2(q.y, q.x); } \
		float2 w = q - b; \
		float k = max(w.y, w.x); \
		if (k <= 0.0) { w = float2(b.y - q.x, -k); } \
		d = sign(k) * length(max(w, float2(0.0, 0.0))); \
	} \
	return d; \
} \
float2 tex_shape_p(float3 co, float repeat, float rotation) { \
	float2 p = (frac(co.xy * max(repeat, 0.0001)) - float2(0.5, 0.5)) * float2(2.0, -2.0); /* Texture rows run down, pointed shapes point up */ \
	float a = rotation * 3.14159265 / 180.0; \
	return float2(p.x * cos(a) - p.y * sin(a), p.x * sin(a) + p.y * cos(a)); \
} \
float tex_shape_mask(float3 co, float type, float size, float rotation, float repeat, float sides, float inner, float softness) { \
	float d = tex_shape_sdf(tex_shape_p(co, repeat, rotation), type, size, sides, inner); \
	float s = max(softness, 0.001); \
	return clamp(0.5 - d / (2.0 * s), 0.0, 1.0); \
} \
float tex_shape_gradient(float3 co, float type, float size, float rotation, float repeat, float sides, float inner) { \
	float d = tex_shape_sdf(tex_shape_p(co, repeat, rotation), type, size, sides, inner); \
	/* 1 at the deepest point: the centre, or the middle of the ring's band */ \
	float depth = -tex_shape_sdf(float2(0.0, 0.0), type, size, sides, inner); \
	if (type > 2.5 && type < 3.5) { depth = size * (1.0 - clamp(inner, 0.0, 0.99)) * 0.5; } \
	return clamp(-d / max(depth, 0.0001), 0.0, 1.0); \
} \
";

// Mesh UVs unless a vector is linked, the shape is drawn per UV tile
static char *shape_texture_node_coord(ui_node_t *node) {
	if (parser_material_get_input_link(node->inputs->buffer[0]) != NULL) {
		return parser_material_parse_vector_input(node->inputs->buffer[0]);
	}
	node_shader_context_add_elem(parser_material_kong->context, "tex", "short2norm");
	return "float3(tex_coord.x, tex_coord.y, 0.0)";
}

static char *shape_texture_node_args(ui_node_t *node, bool softness) {
	char *co       = shape_texture_node_coord(node);
	f32   type     = node->buttons->buffer[0]->default_value->buffer[0];
	char *size     = parser_material_parse_value_input(node->inputs->buffer[1], false);
	char *rotation = parser_material_parse_value_input(node->inputs->buffer[2], false);
	char *repeat   = parser_material_parse_value_input(node->inputs->buffer[3], false);
	char *sides    = parser_material_parse_value_input(node->inputs->buffer[4], false);
	char *inner    = parser_material_parse_value_input(node->inputs->buffer[5], false);
	char *args     = string_tmp("%s, %s, %s, %s, %s, %s, %s", co, f32_to_string_with_zeros(type), size, rotation, repeat, sides, inner);
	if (softness) {
		args = string_tmp("%s, %s", args, parser_material_parse_value_input(node->inputs->buffer[6], false));
	}
	return args;
}

char *shape_texture_node_value(ui_node_t *node, ui_node_socket_t *socket) {
	node_shader_add_function(parser_material_kong, str_tex_shape);
	if (socket == node->outputs->buffer[2]) {
		return string_tmp("tex_shape_gradient(%s)", shape_texture_node_args(node, false));
	}
	return string_tmp("tex_shape_mask(%s)", shape_texture_node_args(node, true));
}

char *shape_texture_node_vector(ui_node_t *node, ui_node_socket_t *socket) {
	return parser_material_to_vec3(shape_texture_node_value(node, socket));
}

static ui_node_socket_t *shape_texture_node_value_socket(char *name, f32 value, f32 min, f32 max) {
	return ui_node_socket_create((ui_node_socket_t){.id            = 0,
	                                                .node_id       = 0,
	                                                .name          = name,
	                                                .type          = "VALUE",
	                                                .color         = 0xffa1a1a1,
	                                                .default_value = f32_array_create_x(value),
	                                                .min           = min,
	                                                .max           = max,
	                                                .precision     = 100,
	                                                .display       = 0});
}

void shape_texture_node_init() {
	char *shape_type_data = string_tmp("%s\n%s\n%s\n%s\n%s\n%s\n%s", _tr("Circle"), _tr("Square"), _tr("Rounded Square"), _tr("Ring"), _tr("Polygon"),
	                                   _tr("Star"), _tr("Cross"));

	ui_node_t *shape_texture_node_def = ui_node_create(
	    (ui_node_t){.id      = 0,
	                .name    = _tr("Shape Texture"),
	                .type    = "TEX_SHAPE",
	                .x       = 0,
	                .y       = 0,
	                .color   = 0xff4982a0,
	                .inputs  = any_array_create_from_raw(
                        (void *[]){
                            ui_node_socket_create((ui_node_socket_t){.id            = 0,
	                                                                  .node_id       = 0,
	                                                                  .name          = _tr("Vector"),
	                                                                  .type          = "VECTOR",
	                                                                  .color         = 0xff6363c7,
	                                                                  .default_value = f32_array_create_xyz(0.0, 0.0, 0.0),
	                                                                  .min           = 0.0,
	                                                                  .max           = 1.0,
	                                                                  .precision     = 100,
	                                                                  .display       = 0}),
                            shape_texture_node_value_socket(_tr("Size"), 0.8, 0.0, 1.0),
                            shape_texture_node_value_socket(_tr("Rotation"), 0.0, 0.0, 360.0),
                            shape_texture_node_value_socket(_tr("Repeat"), 1.0, 1.0, 32.0),
                            shape_texture_node_value_socket(_tr("Sides"), 5.0, 3.0, 16.0),
                            shape_texture_node_value_socket(_tr("Inner"), 0.5, 0.0, 1.0),
                            shape_texture_node_value_socket(_tr("Softness"), 0.01, 0.0, 1.0),
                        },
                        7),
	                .outputs = any_array_create_from_raw(
	                    (void *[]){
	                        ui_node_socket_create((ui_node_socket_t){.id            = 0,
	                                                                 .node_id       = 0,
	                                                                 .name          = _tr("Color"),
	                                                                 .type          = "RGBA",
	                                                                 .color         = 0xffc7c729,
	                                                                 .default_value = f32_array_create_xyzw(0.8, 0.8, 0.8, 1.0),
	                                                                 .min           = 0.0,
	                                                                 .max           = 1.0,
	                                                                 .precision     = 100,
	                                                                 .display       = 0}),
	                        shape_texture_node_value_socket(_tr("Mask"), 1.0, 0.0, 1.0),
	                        shape_texture_node_value_socket(_tr("Gradient"), 1.0, 0.0, 1.0),
	                    },
	                    3),
	                .buttons = any_array_create_from_raw(
	                    (void *[]){
	                        ui_node_button_create((ui_node_button_t){.name          = _tr("Shape"),
	                                                                 .type          = "ENUM",
	                                                                 .output        = 0,
	                                                                 .default_value = f32_array_create_x(0),
	                                                                 .data          = u8_array_create_from_string(shape_type_data),
	                                                                 .min           = 0.0,
	                                                                 .max           = 1.0,
	                                                                 .precision     = 100,
	                                                                 .height        = 0}),
	                    },
	                    1),
	                .width   = 0,
	                .flags   = 0});

	any_array_push(nodes_material_texture, shape_texture_node_def);
	any_map_set(parser_material_node_vectors, "TEX_SHAPE", shape_texture_node_vector);
	any_map_set(parser_material_node_values, "TEX_SHAPE", shape_texture_node_value);
}
