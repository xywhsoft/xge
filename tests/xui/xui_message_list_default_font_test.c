#include "xui.h"
#include "xui_document_ui.h"
#include "xui_test_recorder.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

enum { BODY, FIXED, TITLE, DOCUMENT, MENU, TEXT_COUNT };
static const char* const markers[TEXT_COUNT] = {
	"Inherited body", "Fixed body", "Aux title", "Doc row ", "Ctrl+C"
};
static struct { xui_font font; int count, mixed; } drawn[TEXT_COUNT];
static xui_draw_text_proc base_draw;
static xui_draw_rect_fill_proc base_fill;
static xui_text_shape_proc base_shape;
static xui_font fail_shape_font;
static const char* phase;
static int fills, checks, failures;

#define CHECK(expr) do { \
	++checks; \
	if (!(expr)) { ++failures; printf("%s, line %d: %s\n", phase, __LINE__, #expr); } \
} while (0)
#define REQUIRE(expr) do { \
	++checks; \
	if (!(expr)) { ++failures; printf("%s, line %d: %s\n", phase, __LINE__, #expr); goto done; } \
} while (0)

static int track_draw(xui_test_hooks group, xui_draw_context draw, const xui_text_item_t* item,
	xui_rect_t rect, uint32_t color, uint32_t flags)
{
	int status = base_draw(group, draw, item, rect, color, flags);
	if (status != XUI_OK || !item || !item->sText) return status;
	size_t length = item->iTextSize < 0 ? strlen(item->sText) : (size_t)item->iTextSize;
	for (int i = 0; i < TEXT_COUNT; ++i) {
		size_t n = strlen(markers[i]);
		if ((i == DOCUMENT ? length >= n : length == n) && !memcmp(item->sText, markers[i], n)) {
			if (drawn[i].count && drawn[i].font != item->pFont) drawn[i].mixed = 1;
			drawn[i].font = item->pFont;
			++drawn[i].count;
		}
	}
	return status;
}

static int saw(int which, xui_font font)
{
	return drawn[which].count && !drawn[which].mixed && drawn[which].font == font;
}

static int track_fill(xui_test_hooks group, xui_draw_context draw, xui_rect_t rect, uint32_t color)
{
	++fills;
	return base_fill(group, draw, rect, color);
}

static int track_shape(xui_test_hooks group, const xui_text_item_t* item, xui_text_shape_t* shape)
{
	if (fail_shape_font && item && item->pFont == fail_shape_font) {
		fail_shape_font = NULL;
		return XUI_ERROR_OUT_OF_MEMORY;
	}
	return base_shape(group, item, shape);
}

typedef struct fixture_t {
	xui_test_recorder_t group;
	xui_context context;
	xui_widget root;
	xui_font a, b;
} fixture_t;

static const xui_context_desc_t context_desc = {
	.iSize = sizeof(context_desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED
};

static int init(fixture_t* f, int with_default)
{
	xuiTestRecorderInit(&f->group);
	base_draw = f->group.hooks.drawText;
	base_fill = f->group.hooks.drawRectFill;
	base_shape = f->group.hooks.textShape;
	f->group.hooks.drawText = track_draw;
	f->group.hooks.drawRectFill = track_fill;
	f->group.hooks.textShape = track_shape;
	return xuiCreateEx(&context_desc, &f->context) == XUI_OK &&
		xuiTestRecord(f->context, &f->group.hooks) == XUI_OK &&
		xuiInputViewport(f->context, 920, 240) == XUI_OK &&
		f->group.hooks.fontLoadMemory(&f->group.hooks, &f->a, "a", 1, 16, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		f->group.hooks.fontLoadMemory(&f->group.hooks, &f->b, "b", 1, 36, XUI_FONT_FORMAT_TTF) == XUI_OK &&
		(!with_default || xuiSetDefaultFont(f->context, f->a) == XUI_OK) &&
		xuiWidgetCreate(f->context, &f->root) == XUI_OK &&
		xuiWidgetSetRect(f->root, (xui_rect_t){0, 0, 920, 240}) == XUI_OK &&
		xuiSetRootWidget(f->context, f->root) == XUI_OK;
}

static void cleanup(fixture_t* f)
{
	if (f->context) CHECK(xuiDestroyChecked(f->context) == XUI_OK);
	if (f->a) f->group.hooks.fontDestroy(&f->group.hooks, f->a);
	if (f->b) f->group.hooks.fontDestroy(&f->group.hooks, f->b);
}

static void prepare(fixture_t* f)
{
	memset(drawn, 0, sizeof(drawn));
	fills = 0;
	/* No geometry query or widget invalidation before cache preparation. */
	CHECK(xuiRenderPrepare(f->context) == XUI_OK);
}

static int create_list(fixture_t* f, xui_widget* out, xui_font font,
	const xui_message_node_t* nodes, int count, int x)
{
	const xui_message_list_desc_t desc = {.iSize = sizeof(desc), .pFont = font,
		.arrNodes = nodes, .iNodeCount = count};
	return xuiMessageListCreate(f->context, out, &desc) == XUI_OK &&
		xuiWidgetSetRect(*out, (xui_rect_t){x, 10, 420, 160}) == XUI_OK &&
		xuiWidgetAddChild(f->root, *out) == XUI_OK;
}

static void body_case(void)
{
	fixture_t f = {0};
	xui_widget list = NULL, fixed = NULL;
	xui_message_node_t nodes[10];
	for (int i = 0; i < 10; ++i) nodes[i] = (xui_message_node_t){.iSize = sizeof(nodes[i]),
		.iType = XUI_MESSAGE_NODE_OTHER, .sText = markers[BODY]};
	nodes[3] = (xui_message_node_t){.iSize = sizeof(nodes[3]), .iType = XUI_MESSAGE_NODE_AUXILIARY,
		.sTitle = markers[TITLE], .sText = "details"};
	const xui_message_node_t fixed_node = {.iSize = sizeof(fixed_node),
		.iType = XUI_MESSAGE_NODE_OTHER, .sText = markers[FIXED]};
	phase = "body: warm inherited and explicit caches with A";
	REQUIRE(init(&f, 1) && create_list(&f, &list, NULL, nodes, 10, 10) &&
		create_list(&f, &fixed, f.a, &fixed_node, 1, 470));
	xui_rect_t anchor = xuiMessageListGetNodeRect(list, 2);
	xui_rect_t fixed_row = xuiMessageListGetNodeRect(fixed, 0);
	CHECK(anchor.fY > 0 && anchor.fH > 0);
	CHECK(xuiMessageListSetScroll(list, anchor.fY + 4) == XUI_OK);
	xui_accessible_node_t accessible = {.iSize = sizeof(accessible)};
	REQUIRE(xuiWidgetGetAccessibleNode(list, 3, &accessible) == XUI_OK &&
		xuiWidgetPerformAccessibleSelection(list, accessible.iId, 0, 9) == XUI_OK);
	char selection[64] = {0}, after[64] = {0};
	int needed = xuiMessageListGetSelectedText(list, selection, sizeof(selection));
	CHECK(needed > 1 && !strcmp(selection, "Inherited"));
	int selected = xuiMessageListGetSelected(list);
	CHECK(selected == 2);
	prepare(&f);
	CHECK(saw(BODY, f.a) && saw(TITLE, f.a) && saw(FIXED, f.a));
	CHECK(xuiWidgetGetCacheSurface(list, 0) && xuiWidgetGetCacheSurface(fixed, 0));

	phase = "body: default A to B";
	CHECK(xuiSetDefaultFont(f.context, f.b) == XUI_OK);
	prepare(&f);
	CHECK(saw(BODY, f.b) && saw(TITLE, f.b));
	CHECK(drawn[FIXED].count == 0);
	CHECK(xuiMessageListGetFont(list) == f.b && xuiMessageListGetFont(fixed) == f.a);
	float scroll = xuiMessageListGetScroll(list);
	xui_rect_t larger = xuiMessageListGetNodeRect(list, 2);
	CHECK(larger.fH > anchor.fH && scroll > anchor.fY + 4 && fabsf(scroll - larger.fY - 4) < .5f);
	CHECK(xuiMessageListGetNodeRect(fixed, 0).fH == fixed_row.fH);
	CHECK(xuiMessageListGetSelected(list) == selected &&
		xuiMessageListGetSelectedText(list, after, sizeof(after)) == needed && !strcmp(selection, after));
	printf("Body row height: %d -> %d; scroll: %d -> %.0f\n", anchor.fH, larger.fH, anchor.fY + 4, scroll);

	phase = "body: same default and inherited NULL setter keep caches warm";
	CHECK(xuiSetDefaultFont(f.context, f.b) == XUI_OK && xuiMessageListSetFont(list, NULL) == XUI_OK);
	prepare(&f);
	CHECK(!drawn[BODY].count && !drawn[TITLE].count && !drawn[FIXED].count);

	phase = "body: reset explicit list to inherit B, then replace with A";
	CHECK(xuiMessageListSetFont(fixed, NULL) == XUI_OK);
	prepare(&f);
	CHECK(saw(FIXED, f.b) && xuiMessageListGetFont(fixed) == f.b);
	CHECK(xuiSetDefaultFont(f.context, f.a) == XUI_OK);
	prepare(&f);
	CHECK(saw(BODY, f.a) && saw(TITLE, f.a) && saw(FIXED, f.a));
done:
	cleanup(&f);
}

static void late_case(void)
{
	fixture_t f = {0};
	xui_widget list = NULL;
	const xui_message_node_t node = {.iSize = sizeof(node), .iType = XUI_MESSAGE_NODE_OTHER, .sText = markers[BODY]};
	phase = "late default: warm without a font";
	REQUIRE(init(&f, 0) && create_list(&f, &list, NULL, &node, 1, 10));
	prepare(&f);
	CHECK(xuiMessageListGetFont(list) == NULL && xuiWidgetGetCacheSurface(list, 0) && !drawn[BODY].count);
	phase = "late default: install first font and remove it";
	CHECK(xuiSetDefaultFont(f.context, f.b) == XUI_OK);
	prepare(&f);
	CHECK(xuiMessageListGetFont(list) == f.b && saw(BODY, f.b));
	CHECK(xuiSetDefaultFont(f.context, NULL) == XUI_OK);
	prepare(&f);
	CHECK(xuiMessageListGetFont(list) == NULL && fills > 0 && !drawn[BODY].count);
done:
	cleanup(&f);
}

static void document_case(void)
{
	fixture_t f = {0};
	xui_widget list = NULL;
	xui_document doc = NULL;
	xui_document_transaction txn = NULL;
	xui_doc_position_t before = {0}, after = {0};
	const xui_message_node_t node = {.iSize = sizeof(node), .iType = XUI_MESSAGE_NODE_OTHER,
		.sId = "document", .sText = "fallback"};
	phase = "document: build and scroll into rich message";
	REQUIRE(init(&f, 1) && create_list(&f, &list, NULL, &node, 1, 10) &&
		xuiDocumentCreate(NULL, &doc) == XUI_OK && xuiDocumentBeginTransaction(doc, NULL, &txn) == XUI_OK);
	for (int i = 0; i < 60; ++i) {
		xui_doc_node_id paragraph = 0, text_id = 0;
		char text[32];
		snprintf(text, sizeof(text), "Doc row %02d", i);
		const xui_doc_node_desc_t block = {.iSize = sizeof(block), .iKind = XUI_DOC_PARAGRAPH};
		const xui_doc_node_desc_t run = {.iSize = sizeof(run), .iKind = XUI_DOC_TEXT,
			.sText = text, .iTextBytes = strlen(text)};
		REQUIRE(xuiDocumentTxnInsertNode(txn, 1, XUI_DOCUMENT_APPEND, &block, &paragraph) == XUI_OK &&
			xuiDocumentTxnInsertNode(txn, paragraph, XUI_DOCUMENT_APPEND, &run, &text_id) == XUI_OK);
	}
	REQUIRE(xuiDocumentTxnCommit(txn, NULL) == XUI_OK);
	const xui_message_document_desc_t binding = {.iSize = sizeof(binding), .pDocument = doc};
	REQUIRE(xuiMessageListSetNodeDocument(list, "document", &binding) == XUI_OK &&
		xuiMessageListSetScroll(list, 435) == XUI_OK);
	prepare(&f);
	CHECK(saw(DOCUMENT, f.a));
	xui_rect_t bubble = xuiMessageListGetBubbleRect(list, 0);
	const int x = 10 + bubble.fX + 24, y = 30;
	CHECK(xuiMessageListHitNodeDocument(list, "document", x, y, &before) == XUI_OK &&
		before.iKind == XUI_DOC_POSITION_TEXT && before.iNodeId > 3);
	xui_accessible_node_t accessible = {.iSize = sizeof(accessible)};
	REQUIRE(xuiWidgetGetAccessibleNode(list, 1, &accessible) == XUI_OK &&
		xuiWidgetPerformAccessibleSelection(list, accessible.iId, 0, 10) == XUI_OK);
	char selected[64] = {0}, selection_after[64] = {0};
	int needed = xuiMessageListGetSelectedText(list, selected, sizeof(selected));
	CHECK(needed > 1 && !strcmp(selected, "Doc row 00"));
	prepare(&f);
	float old_scroll = xuiMessageListGetScroll(list);

	phase = "document: default A to B preserves the visible paragraph";
	CHECK(xuiSetDefaultFont(f.context, f.b) == XUI_OK);
	prepare(&f);
	float scroll = xuiMessageListGetScroll(list);
	CHECK(saw(DOCUMENT, f.b) && scroll > old_scroll + 100);
	CHECK(xuiMessageListGetNodeDocument(list, "document") == doc &&
		xuiMessageListHitNodeDocument(list, "document", x, y, &after) == XUI_OK && after.iNodeId == before.iNodeId);
	CHECK(xuiMessageListGetSelectedText(list, selection_after, sizeof(selection_after)) == needed &&
		!strcmp(selected, selection_after));
	printf("Document anchor: node %llu -> %llu; scroll: %.0f -> %.0f\n",
		(unsigned long long)before.iNodeId, (unsigned long long)after.iNodeId, old_scroll, scroll);
done:
	if (txn) xuiDocumentTxnRelease(txn);
	cleanup(&f);
	if (doc) xuiDocumentRelease(doc);
}

static void menu_case(void)
{
	fixture_t f = {0};
	xui_widget list = NULL;
	const xui_message_node_t node = {.iSize = sizeof(node), .iType = XUI_MESSAGE_NODE_OTHER, .sText = markers[BODY]};
	phase = "menu: open inherited Copy popup under A";
	REQUIRE(init(&f, 1) && create_list(&f, &list, NULL, &node, 1, 10));
	prepare(&f);
	CHECK(xuiSetFocusWidget(f.context, list) == XUI_OK && xuiMessageListSetSelected(list, 0) == XUI_OK);
	CHECK(xuiInputKeyDown(f.context, XUI_KEY_CONTEXT_MENU, 0) == XUI_OK);
	CHECK(xuiInputKeyUp(f.context, XUI_KEY_CONTEXT_MENU, 0) == XUI_OK);
	prepare(&f);
	CHECK(saw(MENU, f.a));
	phase = "menu: open popup follows default B";
	CHECK(xuiSetDefaultFont(f.context, f.b) == XUI_OK);
	prepare(&f);
	CHECK(saw(MENU, f.b));
	phase = "menu: set explicit A, then reset to inherit B while open";
	CHECK(xuiMessageListSetFont(list, f.a) == XUI_OK);
	prepare(&f);
	CHECK(saw(MENU, f.a));
	CHECK(xuiMessageListSetFont(list, NULL) == XUI_OK);
	prepare(&f);
	CHECK(saw(MENU, f.b));

	phase = "menu: failed body reflow restores live inheritance";
	fail_shape_font = f.a;
	CHECK(xuiMessageListSetFont(list, f.a) == XUI_ERROR_OUT_OF_MEMORY && !fail_shape_font);
	fail_shape_font = NULL;
	CHECK(xuiMessageListGetFont(list) == f.b);
	prepare(&f);
	CHECK(saw(BODY, f.b) && saw(MENU, f.b));
	CHECK(xuiSetDefaultFont(f.context, f.a) == XUI_OK);
	prepare(&f);
	CHECK(saw(BODY, f.a) && saw(MENU, f.a));
done:
	cleanup(&f);
}

static bool owner_hold(const void* payload) { ++*(size_t*)payload; return true; }
static bool owner_drop(const void* payload) { --*(size_t*)payload; return true; }
static bool owner_count(const void* payload, size_t* count) { *count = *(const size_t*)payload; return *count != 0; }
static bool owner_trace(const void* payload, xrtownershipvisitor visit, void* user)
{
	(void)payload; (void)visit; (void)user;
	return true;
}

static int finalize_font(xui_resource_group group, void* payload)
{
	(void)group;
	++**(int**)payload;
	return XUI_OK;
}

static void ownership_case(void)
{
	static const xrtownershipops ops = {owner_count, owner_trace};
	xui_test_recorder_t backend;
	xui_resource_group group = NULL;
	xui_context context = NULL;
	xui_widget list = NULL, fixed = NULL;
	xui_font a = NULL, b = NULL;
	void* payload = NULL;
	size_t refs = 1;
	int drops_a = 0, drops_b = 0;
	const xui_callback_owner_t owner = {{&refs, &ops}, owner_hold, owner_drop};
	phase = "ownership: inherited empty list (including menu) does not retain old default";
	xuiTestRecorderInit(&backend);
	REQUIRE(xuiTestGroupCreate(&backend.hooks, &owner, &group) == XUI_OK &&
		xuiTestGroupContext(group, &context_desc, &context) == XUI_OK);
	REQUIRE(xuiFontCreateOwned(group, sizeof(int*), finalize_font, &a, &payload) == XUI_OK);
	*(int**)payload = &drops_a;
	REQUIRE(xuiFontCreateOwned(group, sizeof(int*), finalize_font, &b, &payload) == XUI_OK);
	*(int**)payload = &drops_b;
	REQUIRE(xuiSetDefaultFont(context, a) == XUI_OK && xuiMessageListCreate(context, &list, NULL) == XUI_OK &&
		xuiMessageListGetFont(list) == a && xuiSetDefaultFont(context, b) == XUI_OK && xuiMessageListGetFont(list) == b);
	REQUIRE(xuiFontReleaseChecked(a) == XUI_OK);
	a = NULL;
	CHECK(drops_a == 1);

	phase = "ownership: explicit font survives caller and Context release until reset";
	const xui_message_list_desc_t desc = {.iSize = sizeof(desc), .pFont = b};
	REQUIRE(xuiMessageListCreate(context, &fixed, &desc) == XUI_OK && xuiSetDefaultFont(context, NULL) == XUI_OK);
	REQUIRE(xuiFontReleaseChecked(b) == XUI_OK);
	b = NULL;
	CHECK(drops_b == 0 && xuiMessageListGetFont(list) == NULL);
	CHECK(xuiMessageListSetFont(fixed, NULL) == XUI_OK && xuiMessageListGetFont(fixed) == NULL && drops_b == 1);
done:
	if (a) CHECK(xuiFontReleaseChecked(a) == XUI_OK);
	if (b) CHECK(xuiFontReleaseChecked(b) == XUI_OK);
	if (context) CHECK(xuiDestroyChecked(context) == XUI_OK);
	if (group) CHECK(xuiInternalGroupReleaseChecked(group) == XUI_OK && refs == 1);
}

int main(int argc, char** argv)
{
	body_case();
	late_case();
	document_case();
	if (argc != 2 || strcmp(argv[1], "--without-menu-contract")) {
		menu_case();
		ownership_case();
	}
	printf("xui_message_list_default_font_test: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
