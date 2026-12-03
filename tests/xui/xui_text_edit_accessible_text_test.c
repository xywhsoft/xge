#include "xui.h"
#include "xui_accessibility_text_internal.h"
#include "xui_test_proxy.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks;
#define CHECK(c) do { ++checks; if (!(c)) { fprintf(stderr, "TextEdit range line %d: %s\n", __LINE__, #c); exit(1); } } while (0)
#define OK(c) CHECK((c) == XUI_OK)

static const char document[] = "Top e\xcc\x81\r\nmiddle \xf0\x9f\x98\x80 marker\r\nthird\r\nfourth\r\nlast";
static const char prefixed[] = "!Top e\xcc\x81\r\nmiddle \xf0\x9f\x98\x80 marker\r\nthird\r\nfourth\r\nlast";

static xui_internal_accessible_text_range* make_range(xui_widget edit, int kind, uint64_t after, double x, double y)
{
	xui_internal_accessible_text_request request = {kind, after, x, y};
	xui_internal_accessible_text_range* out = NULL;
	OK(xuiInternalAccessibilityCreateTextRange(edit, 1, &request, &out));
	CHECK(out != NULL);
	return out;
}

static xui_internal_accessible_text_range* search(xui_internal_accessible_text_range* range, const char* text)
{
	xui_internal_accessible_text_range* found = NULL;
	OK(range->ops->findText(range, text, strlen(text), 0, 1, &found));
	CHECK(found != NULL);
	return found;
}

static void verify_text(xui_internal_accessible_text_range* range, const char* expected)
{
	char text[256];
	uint64_t size = 0;
	OK(range->ops->getText(range, text, sizeof(text), &size));
	CHECK(size == strlen(expected) && !strcmp(expected, text));
}

static uint64_t rects(xui_internal_accessible_text_range* range, xui_rect_t* out, uint64_t capacity)
{
	uint64_t count = 0;
	OK(range->ops->getRects(range, out, capacity, &count));
	return count;
}

static void ends(xui_internal_accessible_text_range* range, uint64_t expected_a, uint64_t expected_b)
{
	uint64_t a, b, size;
	OK(range->ops->getOffsets(range, &a, &b, &size));
	if ( a != expected_a || b != expected_b )
		fprintf(stderr, "Range %llu..%llu/%llu, expected %llu..%llu\n", (unsigned long long)a,
			(unsigned long long)b, (unsigned long long)size,
			(unsigned long long)expected_a, (unsigned long long)expected_b);
	CHECK(a == expected_a && b == expected_b && b <= size);
}

int main(void)
{
	xui_test_proxy_state_t proxy;
	xui_context context;
	xui_widget root, edit;
	xui_font font;
	xui_surface surface;
	xui_rect_t boxes[10];
	xui_test_proxy_state_t* p = &proxy;
	xui_internal_accessible_text_range *whole, *copy, *accent, *marker, *last, *selection, *point, *visible;
	xui_internal_accessible_text_request whole_request = {XUI_INTERNAL_TEXT_DOCUMENT, 0, 0, 0};
	xui_context_desc_t desc = {.iSize = sizeof(desc), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	xui_text_edit_desc_t editor = {.iSize = sizeof(editor), .sText = document};
	xuiTestProxyInit(p);
	OK(xuiCreateEx(&desc, &context));
	OK(xuiSetProxy(context, &p->tProxy));
	OK(p->tProxy.fontLoadMemory(&p->tProxy, &font, "fixture", 7, 16, XUI_FONT_FORMAT_TTF));
	OK(xuiSetDefaultFont(context, font));
	OK(xuiSetViewportSize(context, 320, 160));
	OK(xuiTestSurfaceCreate(p, &surface, 320, 160, XUI_SURFACE_USAGE_TARGET));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	OK(xuiTextEditCreate(context, &edit, &editor));
	OK(xuiWidgetAddChild(root, edit));
	OK(xuiWidgetSetRect(edit, (xui_rect_t){17, 13, 225, 60}));
	OK(xuiLayout(context));

	int status = xuiInternalAccessibilityCreateTextRange(edit, 1, &whole_request, &whole);
	if ( status != XUI_OK ) {
		fprintf(stderr, "TextEdit document range unavailable: %d\n", status);
		xuiDestroy(context);
		p->tProxy.surfaceDestroy(&p->tProxy, surface);
		p->tProxy.fontDestroy(&p->tProxy, font);
		return 2;
	}
	CHECK(whole != NULL);
	verify_text(whole, document);
	accent = search(whole, "\xcc\x81");
	verify_text(accent, "\xcc\x81");
	OK(accent->ops->expand(accent, XUI_INTERNAL_TEXT_GRAPHEME));
	verify_text(accent, "e\xcc\x81");
	marker = search(whole, "MARKER");
	int pos = (int)(strstr(document, "marker") - document);
	ends(marker, pos, pos + 6);
	OK(marker->ops->clone(marker, &copy));
	OK(copy->ops->expand(copy, XUI_INTERNAL_TEXT_LINE));
	verify_text(copy, "middle \xf0\x9f\x98\x80 marker\r\n");
	int moved = 0;
	OK(copy->ops->move(copy, XUI_INTERNAL_TEXT_PARAGRAPH, 1, &moved));
	CHECK(moved == 1);
	verify_text(copy, "third\r\n");
	copy->ops->release(copy);
	CHECK(rects(marker, boxes, 10) == 1 && boxes[0].fY > 13 && boxes[0].fW > 0);
	point = make_range(edit, XUI_INTERNAL_TEXT_POINT, 0, boxes[0].fX + 1, boxes[0].fY + 2);
	ends(point, pos, pos);
	point->ops->release(point);
	OK(marker->ops->select(marker));
	selection = make_range(edit, XUI_INTERNAL_TEXT_SELECTION, 0, 0, 0);
	verify_text(selection, "marker");
	selection->ops->release(selection);

	last = search(whole, "last");
	CHECK(rects(last, boxes, 10) == 0);
	OK(last->ops->scrollIntoView(last, 0));
	CHECK(rects(last, boxes, 10) == 1 && boxes[0].fY + boxes[0].fH <= 73);
	CHECK(rects(accent, boxes, 10) == 0);
	selection = make_range(edit, XUI_INTERNAL_TEXT_SELECTION, 0, 0, 0);
	verify_text(selection, "marker");
	selection->ops->release(selection);
	visible = make_range(edit, XUI_INTERNAL_TEXT_VISIBLE, 0, 0, 0);
	uint64_t start, end, size;
	OK(visible->ops->getOffsets(visible, &start, &end, &size));
	CHECK(start > (uint64_t)pos && end == size);
	visible->ops->release(visible);

	OK(xuiTextEditSetText(edit, prefixed));
	ends(marker, pos + 1, pos + 7);
	verify_text(marker, "marker");
	verify_text(whole, prefixed);
	OK(xuiSetFocusWidget(context, edit));
	OK(xuiTextEditSetSelection(edit, 1, 1));
	xui_ime_composition_t ime = {.iSize = sizeof(ime), .bActive = 1,
		.sText = "preview", .iTextSize = 7, .iCursor = 7, .iSelectionStart = 7, .iSelectionEnd = 7};
	OK(xuiInputImeCompositionEx(context, &ime));
	OK(xuiDispatchPendingEvents(context));
	verify_text(whole, prefixed);
	CHECK(rects(whole, boxes, 10) == 0);
	CHECK(marker->ops->select(marker) == XUI_ERROR_UNSUPPORTED);
	const xui_rect_i_t damage = {0, 0, 320, 160};
	OK(xuiUpdate(context, 0));
	OK(xuiRender(context, surface, &damage, 1));
	verify_text(whole, prefixed);
	ime = (xui_ime_composition_t){.iSize = sizeof(ime), .sText = ""};
	OK(xuiInputImeCompositionEx(context, &ime));
	OK(xuiDispatchPendingEvents(context));
	OK(xuiInputText(context, '?'));
	OK(xuiDispatchPendingEvents(context));
	ends(marker, pos + 2, pos + 8);
	OK(xuiTextEditUndo(edit));
	ends(marker, pos + 1, pos + 7);
	OK(xuiTextEditRedo(edit));
	ends(marker, pos + 2, pos + 8);
	verify_text(marker, "marker");
	OK(xuiTextEditSetMaxLength(edit, pos));
	const char* truncated = "!?Top e\xcc\x81\r\nmiddle ";
	verify_text(whole, truncated);
	ends(marker, strlen(truncated), strlen(truncated));

	OK(xuiTextEditSetMaxLength(edit, 0));
	OK(xuiTextEditSetText(edit, "keep move tail"));
	copy = search(whole, "move");
	OK(copy->ops->select(copy));
	CHECK(rects(copy, boxes, 10) == 1);
	int y = boxes[0].fY + boxes[0].fH / 2;
	OK(xuiInputPointerDown(context, boxes[0].fX + 2, y, XUI_POINTER_BUTTON_LEFT, XUI_POINTER_BUTTON_LEFT));
	OK(xuiDispatchPendingEvents(context));
	OK(xuiInputPointerMove(context, 205, y, XUI_POINTER_BUTTON_LEFT));
	OK(xuiDispatchPendingEvents(context));
	OK(xuiInputPointerUp(context, 205, y, XUI_POINTER_BUTTON_LEFT, 0));
	OK(xuiDispatchPendingEvents(context));
	verify_text(whole, "keep  tailmove");
	ends(copy, 10, 14);
	OK(xuiTextEditUndo(edit));
	verify_text(whole, "keep move tail");
	ends(copy, 5, 9);
	OK(xuiTextEditRedo(edit));
	ends(copy, 10, 14);
	verify_text(copy, "move");
	copy->ops->release(copy);

	const char* wide = "0123456789abcdefghijklmnopqrstuvwxyz\nABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
	const uint64_t newline = (uint64_t)(strchr(wide, '\n') - wide);
	OK(xuiWidgetSetRect(edit, (xui_rect_t){17, 13, 95, 80}));
	OK(xuiTextEditSetText(edit, wide));
	OK(xuiLayout(context));
	OK(xuiTextEditSetScroll(edit, 64, 0));
	visible = make_range(edit, XUI_INTERNAL_TEXT_VISIBLE, 0, 0, 0);
	OK(visible->ops->getOffsets(visible, &start, &end, &size));
	CHECK(start > 0 && end > start && end <= newline);
	visible->ops->release(visible);
	visible = make_range(edit, XUI_INTERNAL_TEXT_VISIBLE_NEXT, end, 0, 0);
	OK(visible->ops->getOffsets(visible, &start, &end, &size));
	CHECK(start > newline + 1 && end > start && end < size);
	visible->ops->release(visible);

	OK(xuiTextEditSetWordWrap(edit, 1));
	OK(xuiWidgetSetRect(edit, (xui_rect_t){17, 13, 103, 60}));
	OK(xuiTextEditSetText(edit, "alpha beta gamma delta epsilon\nsecond"));
	OK(xuiLayout(context));
	copy = search(whole, "beta");
	OK(copy->ops->expand(copy, XUI_INTERNAL_TEXT_PARAGRAPH));
	verify_text(copy, "alpha beta gamma delta epsilon\n");
	OK(copy->ops->expand(copy, XUI_INTERNAL_TEXT_LINE));
	OK(copy->ops->getOffsets(copy, &start, &end, &size));
	CHECK(start == 0 && end > start && end < strlen("alpha beta gamma delta epsilon"));
	copy->ops->release(copy);

	xuiWidgetDestroy(edit);
	CHECK(whole->ops->getOffsets(whole, &start, &end, &size) == XUI_ERROR_INVALID_STATE);
	CHECK(marker->ops->scrollIntoView(marker, 1) == XUI_ERROR_INVALID_STATE);
	xuiDestroy(context);
	whole->ops->release(whole);
	accent->ops->release(accent);
	marker->ops->release(marker);
	last->ops->release(last);
	p->tProxy.surfaceDestroy(&p->tProxy, surface);
	p->tProxy.fontDestroy(&p->tProxy, font);
	printf("TextEdit accessible ranges: %d checks, 0 failures\n", checks);
	return 0;
}
