#include "xge.h"
#include "xui.h"
#include "xui_xrt_port.h"

#include <stdio.h>
#include <string.h>

enum { WIDTH = 2048, HEIGHT = 96, NODE_X = 16, NODE_Y = 12, NODE_W = WIDTH - 32 };
static const char node_id[] = "summary-card";
static const char retained[] = "\xE4\xB8\xAD"; /* U+4E2D */
static const char changed[] = "\xE6\x96\x87"; /* U+6587, same byte length, different ink */
static unsigned char actual[HEIGHT][WIDTH][4], reference[HEIGHT][WIDTH][4];

typedef struct {
	xui_proxy_t proxy;
	xui_context context;
	xui_font font;
	xui_surface target;
	xui_workflow workflow;
	xui_flow_graph graph;
} fixture;

#define REQUIRE(expr) do { if (!(expr)) { fprintf(stderr, "line %d: %s\n", __LINE__, #expr); goto done; } } while (0)
#define OK(expr) ((expr) == XUI_OK)

static int capture(fixture* f, void* pixels)
{
	const xui_rect_i_t damage = {0, 0, WIDTH, HEIGHT};
	xui_proxy p = &f->proxy;
	return OK(xuiUpdate(f->context, 0)) && OK(p->surfaceClear(p, f->target, 0)) &&
		OK(xuiRender(f->context, f->target, &damage, 1)) && OK(p->surfaceReadRGBA(p, f->target, pixels, WIDTH * 4));
}

static int compare(const char* label, int expect_difference)
{
	int count = 0, left = WIDTH, right = -1, top = HEIGHT, bottom = -1;
	for (int y = 0; y < HEIGHT; ++y) {
		for (int x = 0; x < WIDTH; ++x) {
			if (memcmp(actual[y][x], reference[y][x], 4) == 0) continue;
			++count;
			if (x < left) left = x;
			if (x > right) right = x;
			if (y < top) top = y;
			if (y > bottom) bottom = y;
		}
	}
	printf("  %s: %d different pixels", label, count);
	if (count) printf(" within (%d,%d)-(%d,%d)", left, top, right, bottom);
	putchar('\n');
	if (!expect_difference) return count == 0;
	return count > 0 && left >= NODE_X + 12 && right < NODE_X + NODE_W - 12 &&
		top >= NODE_Y + 32 && bottom < NODE_Y + 50;
}

static int raster_case(fixture* f, int whole_summary)
{
	char a[94], b[94], value[100], expected[256];
	memset(a, 'A', sizeof(a) - 1);
	memset(b, 'B', sizeof(b) - 1);
	a[sizeof(a) - 1] = b[sizeof(b) - 1] = '\0';
	/* Field: 89 + 3 bytes retained at 93 available. Whole: 55 + 3 at 59 available.
	 * In both cases the last byte of the budget would split the next glyph. */
	size_t pad = whole_summary ? 55 : 89;
	memset(value, 'C', pad);
	(void)snprintf(value + pad, sizeof(value) - pad, "%s%s", retained, changed);
	int prefix = whole_summary ? snprintf(expected, sizeof(expected), "a=%s, b=%s, c=%.*s", a, b, (int)pad, value) :
		snprintf(expected, sizeof(expected), "a=%.*s", (int)pad, value);
	int passed = 0;
	xvalue* config = xrtValueObject();
	printf("%s cutoff:\n", whole_summary ? "whole summary" : "field");
	REQUIRE(prefix >= 0 && (size_t)prefix + sizeof(retained) <= sizeof(expected));
	REQUIRE(config && xuiXrtValueObjectSetText(config, "a", 1, whole_summary ? a : value,
		strlen(whole_summary ? a : value)));
	if (whole_summary) {
		REQUIRE(xuiXrtValueObjectSetText(config, "b", 1, b, strlen(b)) &&
			xuiXrtValueObjectSetText(config, "c", 1, value, strlen(value)));
	}
	REQUIRE(OK(xuiWorkflowSetNodeConfig(f->workflow, node_id, config)) && capture(f, actual));

	/* Render literal references through the same card and font, bypassing only the formatter. */
	memcpy(expected + prefix, retained, sizeof(retained));
	REQUIRE(OK(xuiFlowGraphSetNodeSummary(f->graph, node_id, expected)) && capture(f, reference));
	passed += compare("literal valid text", 0);
	memcpy(expected + prefix, changed, sizeof(changed));
	REQUIRE(OK(xuiFlowGraphSetNodeSummary(f->graph, node_id, expected)) && capture(f, reference));
	passed += compare("replace final glyph", 1);
	expected[prefix] = '\0';
	REQUIRE(OK(xuiFlowGraphSetNodeSummary(f->graph, node_id, expected)) && capture(f, reference));
	passed += compare("omit final glyph", 1);
done:
	if (config) xrtValueRelease(config);
	return passed;
}

static int render_cases(void* unused)
{
	(void)unused;
	const xui_context_desc_t context_desc = {.iSize = sizeof(context_desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_surface_desc_t surface = {XUI_SURFACE_KIND_TEXTURE, XUI_SURFACE_FORMAT_RGBA8,
		WIDTH, HEIGHT, XUI_SURFACE_USAGE_TARGET | XUI_SURFACE_ALPHA_PREMULTIPLIED};
	const char* font_path = "apps/mapedit/res/fonts/Consolas-with-Yahei_Nerd_Font.ttf";
	const char* ids[] = {"a", "b", "c"};
	fixture f = {.proxy = xuiProxyXge()};
	xvalue* schema = NULL;
	xui_widget widget = NULL;
	int status = xgeBegin(), passed = 0;
	REQUIRE(status == XGE_OK);
	REQUIRE(OK(xuiCreateEx(&context_desc, &f.context)) && OK(xuiSetProxy(f.context, &f.proxy)) &&
		OK(xuiSetViewportSize(f.context, WIDTH, HEIGHT)) &&
		OK(f.proxy.fontLoadFile(&f.proxy, &f.font, font_path, 12, XUI_FONT_FORMAT_TTF)) &&
		OK(xuiSetDefaultFont(f.context, f.font)) && OK(f.proxy.surfaceCreate(&f.proxy, &f.target, &surface)));
	REQUIRE(OK(xuiWorkflowCreate(&f.workflow)) && OK(xuiWorkflowConfigSchemaCreate(&schema)));
	for (size_t i = 0; i < sizeof(ids) / sizeof(*ids); ++i) {
		const xui_workflow_config_field_desc_t field = {.iSize = sizeof(field), .sId = ids[i], .sTitle = ids[i],
			.iKind = XUI_WORKFLOW_CONFIG_FIELD_STRING};
		REQUIRE(OK(xuiWorkflowConfigSchemaAddField(schema, &field)));
	}
	const xui_workflow_node_type_desc_t type = {.iSize = sizeof(type), .sId = "task", .sTitle = "Summary",
		.iVersion = 1, .pConfigSchema = schema};
	REQUIRE(OK(xuiWorkflowRegisterNodeType(f.workflow, &type, NULL)) &&
		OK(xuiWorkflowAddNode(f.workflow, "task", node_id, NULL, NODE_X, NODE_Y, NULL)));
	f.graph = xuiWorkflowGetGraph(f.workflow);
	/* Keep the end of the 254-byte summary within the visible text rectangle. */
	REQUIRE(OK(xuiFlowGraphSetNodeBounds(f.graph, node_id, NODE_X, NODE_Y, NODE_W, 70)));
	const xui_workflow_desc_t desc = {.iSize = sizeof(desc), .pWorkflow = f.workflow};
	REQUIRE(OK(xuiWorkflowWidgetCreate(f.context, &widget, &desc)) &&
		OK(xuiWidgetSetRect(widget, (xui_rect_t){0, 0, WIDTH, HEIGHT})) && OK(xuiSetRootWidget(f.context, widget)));
	passed = raster_case(&f, 0);
	passed += raster_case(&f, 1);
done:
	if (schema) xrtValueRelease(schema);
	if (f.context) xuiDestroy(f.context);
	if (f.workflow) xuiWorkflowDestroy(f.workflow);
	if (f.target) f.proxy.surfaceDestroy(&f.proxy, f.target);
	if (f.font) f.proxy.fontDestroy(&f.proxy, f.font);
	if (status == XGE_OK) status = xgeEnd();
	printf("Workflow summary raster: %d/6 checks passed (backend status %d)\n", passed, status);
	xgeQuit();
	return passed == 6 ? status : XGE_ERROR;
}

int main(void)
{
	const xge_desc_t desc = {.iWidth = WIDTH, .iHeight = HEIGHT, .iFlags = XGE_INIT_OFFSCREEN,
		.iRunMode = XGE_RUN_GAME_LOOP, .sTitle = "Workflow summary pixels"};
	int status = xgeInit(&desc);
	if (status == XGE_OK) {
		status = xgeRun(render_cases, NULL);
		xgeUnit();
	}
	if (status != XGE_OK) fprintf(stderr, "Workflow summary raster failed: %d\n", status);
	return status != XGE_OK;
}
