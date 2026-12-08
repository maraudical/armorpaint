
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
	float2 p = (frac(co.xy * max(floor(repeat + 0.5), 1.0)) - float2(0.5, 0.5)) * float2(2.0, -2.0); /* Texture rows run down, pointed shapes point up */ \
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

// Inputs of each shape type, the shared "Inner" input is named for what it does
typedef struct {
	char *key;
	char *name;
	f32   value;
	f32   min;
	f32   max;
	f32   precision;
} shape_texture_input_t;

static shape_texture_input_t shape_texture_inputs[] = {
    {"Size", "Size", 0.8, 0.0, 1.0, 100},       {"Rotation", "Rotation", 0.0, 0.0, 360.0, 100}, {"Repeat", "Repeat", 1.0, 0.0, 16.0, 1},
    {"Sides", "Sides", 5.0, 3.0, 16.0, 1},       {"Inner", "Inner", 0.5, 0.0, 1.0, 100},         {"Softness", "Softness", 0.01, 0.0, 1.0, 100},
};

#define SHAPE_TEXTURE_INPUTS 6

static char *shape_texture_inner_names[] = {"Corner Radius", "Inner Radius", "Arm Width", "Hole Size"}; // Hole Size: the ring's name in the first version

// Which inputs each type uses: Size, Rotation, Repeat, Sides, Inner, Softness
static bool shape_texture_uses[7][SHAPE_TEXTURE_INPUTS] = {
    {1, 0, 1, 0, 0, 1}, // Circle
    {1, 1, 1, 0, 0, 1}, // Square
    {1, 1, 1, 0, 1, 1}, // Rounded Square
    {1, 0, 1, 0, 1, 1}, // Ring
    {1, 1, 1, 1, 0, 1}, // Polygon
    {1, 1, 1, 1, 1, 1}, // Star
    {1, 1, 1, 0, 1, 1}, // Cross
};

static i32 shape_texture_type(ui_node_t *node) {
	i32 t = (i32)node->buttons->buffer[0]->default_value->buffer[0];
	return t < 0 || t > 6 ? 0 : t;
}

static char *shape_texture_inner_name(i32 type) {
	return type == 2 ? shape_texture_inner_names[0] : type == 3 || type == 5 ? shape_texture_inner_names[1] : shape_texture_inner_names[2];
}

static bool shape_texture_is_key(char *name, i32 k) {
	if (string_equals(name, shape_texture_inputs[k].key)) {
		return true;
	}
	if (k == 4) {
		for (i32 i = 0; i < 4; ++i) {
			if (string_equals(name, shape_texture_inner_names[i])) {
				return true;
			}
		}
	}
	return false;
}

static ui_node_socket_t *shape_texture_input(ui_node_t *node, i32 k) {
	for (i32 i = 1; i < node->inputs->length; ++i) {
		if (shape_texture_is_key(node->inputs->buffer[i]->name, k)) {
			return node->inputs->buffer[i];
		}
	}
	return NULL;
}

// Mesh UVs unless a vector is linked, the shape is drawn per UV tile
static char *shape_texture_node_coord(ui_node_t *node) {
	if (parser_material_get_input_link(node->inputs->buffer[0]) != NULL) {
		return parser_material_parse_vector_input(node->inputs->buffer[0]);
	}
	node_shader_context_add_elem(parser_material_kong->context, "tex", "short2norm");
	return "float3(tex_coord.x, tex_coord.y, 0.0)";
}

// A hidden input takes its default
static char *shape_texture_node_input(ui_node_t *node, i32 k) {
	ui_node_socket_t *s = shape_texture_input(node, k);
	return s != NULL ? parser_material_parse_value_input(s, false) : f32_to_string_with_zeros(shape_texture_inputs[k].value);
}

static char *shape_texture_node_args(ui_node_t *node, bool softness) {
	char *co   = shape_texture_node_coord(node);
	char *args = string_tmp("%s, %s", co, f32_to_string_with_zeros(shape_texture_type(node)));
	for (i32 k = 0; k < 5; ++k) {
		args = string_tmp("%s, %s", args, shape_texture_node_input(node, k));
	}
	if (softness) {
		args = string_tmp("%s, %s", args, shape_texture_node_input(node, 5));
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

static ui_node_socket_t *shape_texture_node_value_socket(i32 id, i32 node_id, char *name, shape_texture_input_t *in) {
	return ui_node_socket_create((ui_node_socket_t){.id            = id,
	                                                .node_id       = node_id,
	                                                .name          = name,
	                                                .type          = "VALUE",
	                                                .color         = 0xffa1a1a1,
	                                                .default_value = f32_array_create_x(in->value),
	                                                .min           = in->min,
	                                                .max           = in->max,
	                                                .precision     = in->precision,
	                                                .display       = 0});
}

// Keeps the inputs to the ones the shape type uses, links to removed inputs are dropped
void shape_texture_node_button(i32 node_id) {
	ui_node_canvas_t *canvas = ui_nodes_get_canvas(true);
	ui_node_t        *node   = ui_get_node(canvas->nodes, node_id);
	i32               type   = shape_texture_type(node);

	ui_node_socket_t_array_t *inputs = any_array_create(0);
	any_array_push(inputs, node->inputs->buffer[0]); // Vector
	bool changed = false;
	for (i32 k = 0; k < SHAPE_TEXTURE_INPUTS; ++k) {
		if (!shape_texture_uses[type][k]) {
			continue;
		}
		char             *name = k == 4 ? shape_texture_inner_name(type) : shape_texture_inputs[k].name;
		ui_node_socket_t *s    = shape_texture_input(node, k);
		if (s == NULL) {
			s       = shape_texture_node_value_socket(ui_get_socket_id(canvas->nodes), node->id, name, &shape_texture_inputs[k]);
			changed = true;
		}
		else if (!string_equals(s->name, name)) {
			s->name = name;
			changed = true;
		}
		any_array_push(inputs, s);
	}
	if (inputs->length != node->inputs->length) {
		changed = true;
	}
	if (!changed) {
		return;
	}

	i32 i = 0;
	while (i < canvas->links->length) {
		ui_node_link_t *l = canvas->links->buffer[i];
		if (l->to_id == node->id && l->to_socket < node->inputs->length) {
			i32 to = array_index_of(inputs, node->inputs->buffer[l->to_socket]);
			if (to < 0) {
				array_splice(canvas->links, i, 1);
				continue;
			}
			l->to_socket = to;
		}
		i++;
	}
	node->inputs = inputs;
	ui_nodes_canvas_changed();
	ui_nodes_hwnd->redraws = 2;
}

void shape_texture_node_init() {
	char *shape_type_data = string_tmp("%s\n%s\n%s\n%s\n%s\n%s\n%s", _tr("Circle"), _tr("Square"), _tr("Rounded Square"), _tr("Ring"), _tr("Polygon"),
	                                   _tr("Star"), _tr("Cross"));

	// Starts as a circle: Size, Repeat and Softness
	ui_node_socket_t_array_t *inputs = any_array_create(0);
	any_array_push(inputs, ui_node_socket_create((ui_node_socket_t){.id            = 0,
	                                                                .node_id       = 0,
	                                                                .name          = _tr("Vector"),
	                                                                .type          = "VECTOR",
	                                                                .color         = 0xff6363c7,
	                                                                .default_value = f32_array_create_xyz(0.0, 0.0, 0.0),
	                                                                .min           = 0.0,
	                                                                .max           = 1.0,
	                                                                .precision     = 100,
	                                                                .display       = 0}));
	for (i32 k = 0; k < SHAPE_TEXTURE_INPUTS; ++k) {
		if (shape_texture_uses[0][k]) {
			any_array_push(inputs, shape_texture_node_value_socket(0, 0, shape_texture_inputs[k].name, &shape_texture_inputs[k]));
		}
	}

	shape_texture_input_t mask = {"Mask", "Mask", 1.0, 0.0, 1.0, 100};
	shape_texture_input_t grad = {"Gradient", "Gradient", 1.0, 0.0, 1.0, 100};
	ui_node_t *shape_texture_node_def = ui_node_create(
	    (ui_node_t){.id      = 0,
	                .name    = _tr("Shape Texture"),
	                .type    = "TEX_SHAPE",
	                .x       = 0,
	                .y       = 0,
	                .color   = 0xff4982a0,
	                .inputs  = inputs,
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
	                        shape_texture_node_value_socket(0, 0, _tr("Mask"), &mask),
	                        shape_texture_node_value_socket(0, 0, _tr("Gradient"), &grad),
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
	                        ui_node_button_create((ui_node_button_t){.name          = "shape_texture_node_button",
	                                                                 .type          = "CUSTOM",
	                                                                 .output        = -1,
	                                                                 .default_value = f32_array_create_x(0),
	                                                                 .data          = NULL,
	                                                                 .min           = 0.0,
	                                                                 .max           = 1.0,
	                                                                 .precision     = 100,
	                                                                 .height        = 0}),
	                    },
	                    2),
	                .width   = 0,
	                .flags   = 0});

	any_array_push(nodes_material_texture, shape_texture_node_def);
	any_map_set(parser_material_node_vectors, "TEX_SHAPE", shape_texture_node_vector);
	any_map_set(parser_material_node_values, "TEX_SHAPE", shape_texture_node_value);
	any_map_set(ui_nodes_custom_buttons, "shape_texture_node_button", shape_texture_node_button);
}
