
#include "../global.h"

#define PAINT_NODE_BUTTON_LAYER 0

static slot_material_t *paint_node_brush        = NULL;
static bool             paint_node_sync_pending = false;
static i32              paint_node_request      = -1;
static slot_layer_t    *paint_node_prev_layer   = NULL;
static i32              paint_node_adding       = -1;

typedef struct {
	char *name;
	char *type;
	char *tex;
	char *swizzle;
} paint_node_channel_t;

// Same order as the Material Output inputs
static paint_node_channel_t paint_node_channels[] = {
    {"Base Color", "RGBA", "texpaint_node", "rgb"},    {"Opacity", "VALUE", "texpaint_node", "a"},       {"Occlusion", "VALUE", "texpaint_node_pack", "r"},
    {"Roughness", "VALUE", "texpaint_node_pack", "g"}, {"Metallic", "VALUE", "texpaint_node_pack", "b"}, {"Normal Map", "VECTOR", "texpaint_node_nor", "rgb"},
    {"Height", "VALUE", "texpaint_node_pack", "a"},
};

#define PAINT_NODE_CHANNELS 7
#define PAINT_NODE_NORMAL   5

static i32 paint_node_channel_index(char *name) {
	// Color and Alpha are the outputs the first paint nodes were saved with
	if (string_equals(name, "Color")) {
		return 0;
	}
	if (string_equals(name, "Alpha")) {
		return 1;
	}
	for (i32 i = 0; i < PAINT_NODE_CHANNELS; ++i) {
		if (string_equals(name, paint_node_channels[i].name)) {
			return i;
		}
	}
	return -1;
}

static bool paint_node_has_channel(ui_node_t *node, i32 channel) {
	for (i32 i = 0; i < node->outputs->length; ++i) {
		if (paint_node_channel_index(node->outputs->buffer[i]->name) == channel) {
			return true;
		}
	}
	return false;
}

slot_layer_t *paint_node_layer(ui_node_t *node) {
	i32 id = node->buttons->buffer[PAINT_NODE_BUTTON_LAYER]->default_value->buffer[0];
	for (i32 i = 0; i < g_project->_->node_layers->length; ++i) {
		slot_layer_t *l = g_project->_->node_layers->buffer[i];
		if (l->id == id) {
			return l;
		}
	}
	return NULL;
}

bool paint_node_is_target() {
	return g_context->layer != NULL && array_index_of(g_project->_->node_layers, g_context->layer) >= 0;
}

static bool paint_node_in_canvas(ui_node_canvas_t *canvas, slot_layer_t *l, i32 depth) {
	for (i32 i = 0; i < canvas->nodes->length; ++i) {
		ui_node_t *n = canvas->nodes->buffer[i];
		if (string_equals(n->type, "PAINT") && paint_node_layer(n) == l) {
			return true;
		}
		if (!string_equals(n->type, "GROUP") || depth <= 0) {
			continue;
		}
		for (i32 j = 0; j < g_project->_->material_groups->length; ++j) {
			ui_node_canvas_t *g = g_project->_->material_groups->buffer[j]->canvas;
			if (string_equals(g->name, n->name) && paint_node_in_canvas(g, l, depth - 1)) {
				return true;
			}
		}
	}
	return false;
}

static slot_material_t *paint_node_paint_with() {
	return paint_node_material != NULL && array_index_of(g_project->_->materials, paint_node_material) >= 0 ? paint_node_material : NULL;
}

// A material reading the target would feed it back into itself
bool paint_node_reads_target(slot_material_t *m) {
	return paint_node_is_target() && paint_node_in_canvas(m->canvas, g_context->layer, 8);
}

bool paint_node_brush_is_color() {
	slot_material_t *m = paint_node_paint_with();
	return paint_node_is_target() && (m == NULL || paint_node_reads_target(m));
}

slot_material_t *paint_node_brush_material() {
	if (!paint_node_is_target()) {
		return g_context->material;
	}
	if (!paint_node_brush_is_color()) {
		return paint_node_paint_with();
	}
	if (paint_node_brush == NULL) {
		paint_node_brush                        = slot_material_create(NULL, NULL);
		paint_node_brush->canvas->links->length = 0;
	}
	ui_node_t *out = parser_material_node_by_type(paint_node_brush->canvas->nodes, "OUTPUT_MATERIAL_PBR");
	if (out != NULL) {
		f32_array_t *col = out->inputs->buffer[0]->default_value;
		col->buffer[0]   = color_get_rb(paint_node_color) / 255.0;
		col->buffer[1]   = color_get_gb(paint_node_color) / 255.0;
		col->buffer[2]   = color_get_bb(paint_node_color) / 255.0;
	}
	return paint_node_brush;
}

static bool paint_node_shares_layer(ui_node_canvas_t *canvas, ui_node_t *node) {
	i32 id = node->buttons->buffer[PAINT_NODE_BUTTON_LAYER]->default_value->buffer[0];
	for (i32 i = 0; i < canvas->nodes->length; ++i) {
		ui_node_t *n = canvas->nodes->buffer[i];
		if (n == node) {
			return false;
		}
		if (string_equals(n->type, "PAINT") && n->buttons->buffer[PAINT_NODE_BUTTON_LAYER]->default_value->buffer[0] == id) {
			return true;
		}
	}
	return false;
}

static ui_node_t *paint_node_selected(ui_node_canvas_t *canvas) {
	i32_array_t *selected = ui_nodes_get_nodes()->nodes_selected_id;
	if (selected->length != 1) {
		return NULL;
	}
	ui_node_t *n = ui_get_node(canvas->nodes, selected->buffer[0]);
	return n != NULL && string_equals(n->type, "PAINT") ? n : NULL;
}

static void paint_node_sync(void *_) {
	paint_node_sync_pending  = false;
	ui_node_canvas_t *canvas = ui_nodes_get_canvas(true);
	bool              added  = false;
	for (i32 i = 0; i < canvas->nodes->length; ++i) {
		ui_node_t *n = canvas->nodes->buffer[i];
		if (!string_equals(n->type, "PAINT")) {
			continue;
		}
		slot_layer_t *l = paint_node_layer(n);
		if (l != NULL && !paint_node_shares_layer(canvas, n)) {
			continue;
		}
		// A pasted or duplicated node gets its own copy of the pixels
		slot_layer_t *nl = l != NULL ? slot_layer_copy(l) : slot_layer_create("", LAYER_SLOT_TYPE_LAYER, NULL);
		if (l == NULL) {
			slot_layer_clear(nl, 0x00000000, NULL, 1.0, 1.0, 0.0);
		}
		nl->name = string_copy(n->name);
		any_array_push(g_project->_->node_layers, nl);
		n->buttons->buffer[PAINT_NODE_BUTTON_LAYER]->default_value->buffer[0] = nl->id;
		added                                                                 = true;
	}

	ui_node_t *target  = paint_node_request >= 0 ? ui_get_node(canvas->nodes, paint_node_request) : paint_node_selected(canvas);
	paint_node_request = -1;
	slot_layer_t *l    = target != NULL ? paint_node_layer(target) : NULL;
	if (l != NULL && g_context->layer != l) {
		if (!paint_node_is_target()) {
			paint_node_prev_layer = g_context->layer;
		}
		context_set_layer(l);
	}
	else if (added) {
		make_material_parse_paint_material(true);
	}
	if (added) {
		ui_nodes_canvas_changed();
	}
	ui_nodes_hwnd->redraws = 2;
}

// Hands the brush back to the layer stack once no paint node owns the target
void paint_node_release_orphan() {
	if (!paint_node_is_target()) {
		return;
	}
	for (i32 i = 0; i < g_project->_->materials->length; ++i) {
		if (paint_node_in_canvas(g_project->_->materials->buffer[i]->canvas, g_context->layer, 0)) {
			return;
		}
	}
	for (i32 i = 0; i < g_project->_->material_groups->length; ++i) {
		if (paint_node_in_canvas(g_project->_->material_groups->buffer[i]->canvas, g_context->layer, 0)) {
			return;
		}
	}
	bool in_stack = paint_node_prev_layer != NULL && array_index_of(g_project->_->layers, paint_node_prev_layer) >= 0;
	context_set_layer(in_stack ? paint_node_prev_layer : g_project->_->layers->buffer[0]);
}

static ui_node_t *paint_node_owner(ui_node_canvas_t *canvas, slot_layer_t *l) {
	for (i32 i = 0; i < canvas->nodes->length; ++i) {
		ui_node_t *n = canvas->nodes->buffer[i];
		if (string_equals(n->type, "PAINT") && paint_node_layer(n) == l) {
			return n;
		}
	}
	return NULL;
}

// Whether the brush writes a channel, the plain color only paints base color and opacity
bool paint_node_target_has(char *channel) {
	if (!paint_node_is_target()) {
		return true;
	}
	i32 c = paint_node_channel_index(channel);
	if (paint_node_brush_is_color() && c > 1) {
		return false;
	}
	ui_node_t *owner = NULL;
	for (i32 i = 0; i < g_project->_->materials->length && owner == NULL; ++i) {
		owner = paint_node_owner(g_project->_->materials->buffer[i]->canvas, g_context->layer);
	}
	for (i32 i = 0; i < g_project->_->material_groups->length && owner == NULL; ++i) {
		owner = paint_node_owner(g_project->_->material_groups->buffer[i]->canvas, g_context->layer);
	}
	return owner == NULL || paint_node_has_channel(owner, c);
}

static void paint_node_add_channel(ui_node_t *node, i32 c) {
	ui_nodes_push_undo(NULL);
	ui_node_canvas_t     *canvas = ui_nodes_get_canvas(true);
	paint_node_channel_t *ch     = &paint_node_channels[c];
	ui_node_socket_t     *s      = nodes_material_create_socket(ui_nodes_get_nodes(), node, ch->name, ch->type, canvas, 0.0, 1.0, NULL);
	if (c == PAINT_NODE_NORMAL) {
		s->color         = 0xff63c763;
		s->default_value = f32_array_create_xyz(0.5, 0.5, 1.0);
	}
	any_array_push(node->outputs, s);
	for (i32 i = node->outputs->length - 1; i > 0 && paint_node_channel_index(node->outputs->buffer[i - 1]->name) > c; --i) {
		ui_nodes_remap_socket(canvas, node, false, i, i - 1);
	}
	ui_nodes_canvas_changed();
	ui_nodes_hwnd->redraws = 2;
}

static void paint_node_add_menu_draw() {
	ui_node_t *node = ui_get_node(ui_nodes_get_canvas(true)->nodes, paint_node_adding);
	if (node == NULL) {
		return;
	}
	for (i32 c = 0; c < PAINT_NODE_CHANNELS; ++c) {
		if (!paint_node_has_channel(node, c) && ui_menu_button(tr(paint_node_channels[c].name), "", ICON_NONE)) {
			paint_node_add_channel(node, c);
		}
	}
}

static void paint_node_socket_changed(ui_node_t *node, ui_node_socket_t *socket, i32 from, i32 to) {
	ui_nodes_canvas_changed();
}

void paint_node_button(i32 node_id) {
	ui_node_canvas_t *canvas = ui_nodes_get_canvas(true);
	ui_node_t        *node   = ui_get_node(canvas->nodes, node_id);
	slot_layer_t     *l      = paint_node_layer(node);
	bool              target = l != NULL && g_context->layer == l;
	bool              select = !target && l != NULL && paint_node_selected(canvas) == node;
	if (ui_button(target ? tr("Painting") : tr("Paint"), UI_ALIGN_CENTER, "") && !target) {
		paint_node_request = node_id;
		select             = true;
	}
	node->buttons->buffer[PAINT_NODE_BUTTON_LAYER]->height = 2; // Nodes saved before the Add button had one row

	g_ui->enabled = node->outputs->length < PAINT_NODE_CHANNELS;
	if (ui_icon_button(tr("Add"), ICON_PLUS, UI_ALIGN_CENTER)) {
		paint_node_adding = node_id;
		ui_menu_draw(&paint_node_add_menu_draw, -1, -1);
	}
	g_ui->enabled = true;
	if ((l == NULL || select || paint_node_shares_layer(canvas, node)) && !paint_node_sync_pending) {
		paint_node_sync_pending = true;
		sys_notify_on_next_frame(&paint_node_sync, NULL);
	}
}

// Layer ids change on load, saved_ids holds the id each loaded node layer had when saved
void paint_node_link_layers(ui_node_canvas_t *canvas, i32_array_t *saved_ids) {
	for (i32 i = 0; i < canvas->nodes->length; ++i) {
		ui_node_t *n = canvas->nodes->buffer[i];
		if (!string_equals(n->type, "PAINT")) {
			continue;
		}
		f32 *id  = &n->buttons->buffer[PAINT_NODE_BUTTON_LAYER]->default_value->buffer[0];
		i32  pos = saved_ids != NULL ? i32_array_index_of(saved_ids, (i32)*id) : -1;
		if (pos >= 0 && pos < g_project->_->node_layers->length) {
			*id = g_project->_->node_layers->buffer[pos]->id;
			continue;
		}
		slot_layer_t *l = slot_layer_create("", LAYER_SLOT_TYPE_LAYER, NULL);
		slot_layer_clear(l, 0x00000000, NULL, 1.0, 1.0, 0.0);
		l->name = string_copy(n->name);
		any_array_push(g_project->_->node_layers, l);
		*id = l->id;
	}
}

static void paint_node_context_menu(ui_node_t *node) {
	slot_layer_t *l = paint_node_layer(node);
	if (l != NULL && ui_menu_button(tr("Save Image"), "", ICON_EXPORT)) {
		ui_nodes_save_image(l->texpaint, node->name);
	}
}

static char *paint_node_sample(ui_node_t *node, ui_node_socket_t *socket, bool vector) {
	slot_layer_t *l = paint_node_layer(node);
	i32           c = paint_node_channel_index(socket->name);
	if (l == NULL || c < 0) {
		return vector ? "float3(0.0, 0.0, 0.0)" : "0.0";
	}
	paint_node_channel_t *ch = &paint_node_channels[c];
	node_shader_add_texture(parser_material_kong, string_tmp("%s%s", ch->tex, l->ext), string_tmp("_%s%s", ch->tex, l->ext));
	bool  single  = string_length(ch->swizzle) == 1;
	char *swizzle = vector && single ? string_tmp("%s%s%s", ch->swizzle, ch->swizzle, ch->swizzle) : !vector && !single ? "r" : ch->swizzle;
	return string_tmp("sample(%s%s, sampler_linear, tex_coord).%s", ch->tex, l->ext, swizzle);
}

char *paint_node_vector(ui_node_t *node, ui_node_socket_t *socket) {
	return paint_node_sample(node, socket, true);
}

char *paint_node_value(ui_node_t *node, ui_node_socket_t *socket) {
	return paint_node_sample(node, socket, false);
}

void paint_node_init() {

	ui_node_t *paint_node_def = ui_node_create((
	    ui_node_t){.id     = 0,
	               .name   = _tr("Paint"),
	               .type   = "PAINT",
	               .x      = 0,
	               .y      = 0,
	               .color  = 0xffb34f5a,
	               .inputs = any_array_create_from_raw((void *[]){}, 0),
	               .outputs =
	                   any_array_create_from_raw((void *[]){ui_node_socket_create((ui_node_socket_t){.id            = 0,
	                                                                                                 .node_id       = 0,
	                                                                                                 .name          = _tr("Base Color"),
	                                                                                                 .type          = "RGBA",
	                                                                                                 .color         = 0xffc7c729,
	                                                                                                 .default_value = f32_array_create_xyzw(0.0, 0.0, 0.0, 1.0),
	                                                                                                 .min           = 0.0,
	                                                                                                 .max           = 1.0,
	                                                                                                 .precision     = 100,
	                                                                                                 .display       = 0}),
	                                                        ui_node_socket_create((ui_node_socket_t){.id            = 0,
	                                                                                                 .node_id       = 0,
	                                                                                                 .name          = _tr("Opacity"),
	                                                                                                 .type          = "VALUE",
	                                                                                                 .color         = 0xffa1a1a1,
	                                                                                                 .default_value = f32_array_create_x(0.0),
	                                                                                                 .min           = 0.0,
	                                                                                                 .max           = 1.0,
	                                                                                                 .precision     = 100,
	                                                                                                 .display       = 0})},
	                                             2),
	               .buttons = any_array_create_from_raw((void *[]){ui_node_button_create((ui_node_button_t){.name          = "paint_node_button",
	                                                                                                        .type          = "CUSTOM",
	                                                                                                        .output        = -1,
	                                                                                                        .default_value = f32_array_create_x(-1),
	                                                                                                        .data          = NULL,
	                                                                                                        .min           = 0.0,
	                                                                                                        .max           = 1.0,
	                                                                                                        .precision     = 100,
	                                                                                                        .height        = 2})},
	                                                    1),
	               .width   = 0,
	               .flags   = 0});

	any_array_push(nodes_material_input, paint_node_def);
	any_map_set(parser_material_node_vectors, "PAINT", paint_node_vector);
	any_map_set(parser_material_node_values, "PAINT", paint_node_value);
	any_map_set(ui_nodes_custom_buttons, "paint_node_button", paint_node_button);
	any_map_set(ui_nodes_context_menus, "PAINT", paint_node_context_menu);
	ui_nodes_register_socket_menu("PAINT", (ui_nodes_socket_menu_t){.outputs = true, .fixed = true, .changed = paint_node_socket_changed});
}
