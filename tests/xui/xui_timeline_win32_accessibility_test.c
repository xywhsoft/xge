#define COBJMACROS
#define INITGUID
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "xui_native_accessibility_internal.h"
#include "xui_test_proxy.h"

enum { WIDTH = 420, HEIGHT = 300, TRACKS = 12, FRAMES = 1000000, START = 70 };
enum { FOCUS_ONLY = WM_APP + 1, BLUR, NODE_COUNT, ACTIVE, SCROLL_STATE, MOVE,
	REMOVE, SHRINK, REGROW, CLEAR, CLIP, WARM, VETO, REMOVE_ON_SELECT,
	VIEWPORT_NAME, POINT_BLOCKER, SCROLLBAR_POINT, CLIP_PARENT, POINT_BUDGET, POINT_READS };
static xui_context context;
static xui_widget timeline, other, blocker, blocker_parent, clip_parent, point_budget;
static int checks, failures, selection_base, frame_base, veto, remove_on_select;
static unsigned point_reads, point_counts;

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define REQUIRE(c) do { if (!(c)) { fprintf(stderr, "Setup line %d: %s\n", __LINE__, #c); ExitProcess(2); } } while (0)
#define OK(c) REQUIRE((c) == XUI_OK)
#define HR(c) do { HRESULT hr_ = (c); if (FAILED(hr_)) { fprintf(stderr, "Setup line %d: %s (%08lx)\n", \
	__LINE__, #c, (unsigned long)hr_); ExitProcess(2); } } while (0)
#define CHECK(c, name) do { int pass_ = !!(c); ++checks; failures += !pass_; \
	printf("%s: %s\n", pass_ ? "PASS" : "FAIL", name); } while (0)

static void update(void)
{
	OK(xuiLayout(context));
	OK(xuiUpdate(context, 0));
}

static int probe_count(xui_widget widget, void* user)
{
	(void)widget;
	if (!user) return 2;
	++point_counts;
	return 4097;
}

static int probe_node(xui_widget widget, int index, xui_accessible_node_t* node, void* user)
{
	node->iId = (uint64_t)index + 1;
	node->iParentId = index == 0 ? 0 : 1;
	node->iRole = index == 0 ? XUI_ACCESSIBLE_ROLE_GROUP : XUI_ACCESSIBLE_ROLE_TEXT;
	if (user) {
		++point_reads;
		node->sName = "Clipped child";
		node->tBounds = index == 4096 ? (xui_rect_t){120, 40, 210, 74} : (xui_rect_t){1, 1, 1, 1};
	} else {
		node->sName = index == 0 ? "Clipping owner" : "Owner's overflow item";
		node->tBounds = index == 0 ? xuiWidgetGetWorldRect(widget) : (xui_rect_t){165, 175, 20, 20};
	}
	return XUI_OK;
}

static int changing(xui_widget widget, int track, int change, void* user)
{
	(void)user;
	if (change == XUI_TIMELINE_LAYER_CHANGE_SELECT && remove_on_select) {
		remove_on_select = 0;
		OK(xuiTimeLineViewRemoveLayer(widget, track));
	}
	return !veto;
}

static LRESULT CALLBACK provider_proc(HWND window, UINT message, WPARAM wp, LPARAM lp)
{
	switch (message) {
	case FOCUS_ONLY: {
		float x = -1, y = -1;
		OK(xuiTimeLineViewGetOffset(timeline, &x, &y));
		int selections = xuiTimeLineViewGetSelectionChangeCount(timeline) - selection_base;
		int frames = xuiTimeLineViewGetCurrentFrameChangeCount(timeline) - frame_base;
		printf("Native focus: frame=%d, selection=%d, selection delta=%d, playhead delta=%d, offset=(%.0f,%.0f)\n",
			xuiTimeLineViewGetCurrentFrame(timeline), xuiTimeLineViewGetSelectionCount(timeline),
			selections, frames, x, y);
		return xuiGetFocusWidget(context) == timeline && selections == 0 && frames == 0 && x == 0 && y == 0 &&
			xuiTimeLineViewGetSelectionCount(timeline) == 2 && xuiTimeLineViewIsFrameSelected(timeline, 0, 2) &&
			xuiTimeLineViewIsFrameSelected(timeline, 1, 3);
	}
	case BLUR:
		OK(xuiSetFocusWidget(context, other));
		break;
	case NODE_COUNT:
		return xuiWidgetGetAccessibleNodeCount(timeline);
	case ACTIVE: {
		xui_timeline_layer_t track;
		return xuiTimeLineViewGetLayer(timeline, (int)wp, &track) == XUI_OK && track.bSelected &&
			xuiTimeLineViewGetCurrentFrame(timeline) == (int)lp &&
			xuiTimeLineViewGetSelectionChangeCount(timeline) == selection_base;
	}
	case SCROLL_STATE: {
		float x = 0, y = 0;
		OK(xuiTimeLineViewGetOffset(timeline, &x, &y));
		printf("Scroll offset=(%.0f,%.0f)\n", x, y);
		return (x > 0 ? 1 : 0) | (y > 0 ? 2 : 0);
	}
	case MOVE:
		OK(xuiTimeLineViewMoveLayer(timeline, TRACKS - 1, 0));
		break;
	case REMOVE:
		OK(xuiTimeLineViewRemoveLayer(timeline, 0));
		break;
	case SHRINK:
		OK(xuiTimeLineViewSetFrameCount(timeline, 9));
		break;
	case REGROW:
		OK(xuiTimeLineViewSetFrameCount(timeline, FRAMES));
		OK(xuiTimeLineViewSetCurrentFrame(timeline, START));
		break;
	case CLEAR:
		OK(xuiTimeLineViewClear(timeline));
		OK(xuiTimeLineViewAddLayer(timeline, "Replacement", NULL));
		break;
	case CLIP:
		OK(xuiWidgetSetRect(timeline, (xui_rect_t){20, HEIGHT - 32, 320, 108}));
		OK(xuiTimeLineViewSetOffset(timeline, 0, 0));
		OK(xuiTimeLineViewSetCurrentFrame(timeline, 0));
		break;
	case CLIP_PARENT:
		OK(xuiWidgetSetRect(clip_parent, (xui_rect_t){0, 0, WIDTH, HEIGHT - 3}));
		break;
	case WARM: {
		update();
		uint32_t before = xuiWidgetGetAccessibilityRevision(timeline);
		for (int i = 0; i < 32; ++i) OK(xuiTimeLineViewSetCurrentFrame(timeline, START));
		update();
		uint32_t delta = xuiWidgetGetAccessibilityRevision(timeline) - before;
		printf("32 identical playhead writes: accessibility revision delta=%lu\n", (unsigned long)delta);
		return delta;
	}
	case VETO:
		veto = (int)wp;
		break;
	case REMOVE_ON_SELECT:
		remove_on_select = 1;
		break;
	case VIEWPORT_NAME:
		OK(xuiWidgetSetAccessibleName(xuiTimeLineViewGetViewportWidget(timeline), wp ? "Named viewport" : NULL));
		break;
	case POINT_BLOCKER:
		if (wp) {
			POINT where = {LOWORD(lp), HIWORD(lp)};
			REQUIRE(ScreenToClient(window, &where));
			OK(xuiWidgetSetRect(blocker, (xui_rect_t){(float)where.x - 5, (float)where.y - 5, 10, 10}));
			OK(xuiWidgetSetLayer(blocker_parent, wp == 3 ? XUI_LAYER_FLOATING : XUI_LAYER_NORMAL, wp == 1 ? 0 : -1));
		}
		OK(xuiWidgetSetVisible(blocker_parent, wp != 0));
		break;
	case SCROLLBAR_POINT: {
		xui_widget bar = xuiScrollFrameGetVScrollBarWidget(xuiTimeLineViewGetFrameWidget(timeline));
		REQUIRE(bar && xuiWidgetGetEffectiveVisible(bar));
		xui_rect_t rect = xuiWidgetGetWorldRect(bar);
		REQUIRE(rect.fW >= 2 && rect.fH >= 2);
		POINT where = {(LONG)(rect.fX + rect.fW / 2), (LONG)(rect.fY + rect.fH / 2)};
		REQUIRE(ClientToScreen(window, &where));
		return MAKELPARAM(where.x, where.y);
	}
	case POINT_BUDGET:
		OK(xuiWidgetSetVisible(point_budget, wp != 0));
		update();
		point_reads = point_counts = 0;
		return 1;
	case POINT_READS:
		printf("Point budget: clipped descendant count calls=%u node reads=%u\n", point_counts, point_reads);
		return point_counts + point_reads;
	default:
		return DefWindowProcW(window, message, wp, lp);
	}
	update();
	return 1;
}

static IUIAutomationElement* find(IUIAutomation* ui, IUIAutomationElement* parent, const wchar_t* name)
{
	IUIAutomationCondition* condition = NULL;
	IUIAutomationElement* element = NULL;
	VARIANT value = {.vt = VT_BSTR, .bstrVal = SysAllocString(name)};
	REQUIRE(value.bstrVal);
	HR(IUIAutomation_CreatePropertyCondition(ui, UIA_NamePropertyId, value, &condition));
	VariantClear(&value);
	HR(IUIAutomationElement_FindFirst(parent, TreeScope_Descendants, condition, &element));
	IUIAutomationCondition_Release(condition);
	return element;
}

static IUnknown* pattern(IUIAutomationElement* element, PATTERNID id)
{
	IUnknown* out = NULL;
	HR(IUIAutomationElement_GetCurrentPattern(element, id, &out));
	return out;
}

static int same(IUIAutomation* ui, IUIAutomationElement* a, IUIAutomationElement* b)
{
	BOOL equal = FALSE;
	return a && b && SUCCEEDED(IUIAutomation_CompareElements(ui, a, b, &equal)) && equal;
}

static IUIAutomationElement* element_at(IUIAutomation* ui, POINT point)
{
	IUIAutomationElement* element = NULL;
	HR(IUIAutomation_ElementFromPoint(ui, point, &element));
	return element;
}

static void check_point_name(IUIAutomation* ui, POINT point, const wchar_t* expected, const char* check)
{
	IUIAutomationElement* element = element_at(ui, point);
	BSTR name = NULL;
	if (element) HR(IUIAutomationElement_get_CurrentName(element, &name));
	CHECK(name && !wcscmp(name, expected), check);
	if (name) SysFreeString(name);
	if (element) IUIAutomationElement_Release(element);
}

static int selected(IUIAutomation* ui, IUIAutomationSelectionPattern* selection, IUIAutomationElement* expected)
{
	IUIAutomationElementArray* array = NULL;
	IUIAutomationElement* item = NULL;
	int count = -1;
	HR(IUIAutomationSelectionPattern_GetCurrentSelection(selection, &array));
	REQUIRE(array);
	HR(IUIAutomationElementArray_get_Length(array, &count));
	if (count == 1) HR(IUIAutomationElementArray_GetElement(array, 0, &item));
	int result = same(ui, item, expected);
	if (item) IUIAutomationElement_Release(item);
	IUIAutomationElementArray_Release(array);
	return result;
}

static int focused(IUIAutomationElement* element)
{
	BOOL flag = FALSE;
	return element && SUCCEEDED(IUIAutomationElement_get_CurrentHasKeyboardFocus(element, &flag)) && flag;
}

static int offscreen(IUIAutomationElement* element)
{
	BOOL flag = FALSE;
	HR(IUIAutomationElement_get_CurrentIsOffscreen(element, &flag));
	return flag;
}

static int retired(IUIAutomationElement* element)
{
	BSTR name = NULL;
	HRESULT hr = IUIAutomationElement_get_CurrentName(element, &name);
	SysFreeString(name);
	printf("Retained reference: CurrentName=%08lx\n", (unsigned long)hr);
	return hr == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
}

static int client(HWND window)
{
	IUIAutomation* ui = NULL;
	IUIAutomationElement *host = NULL, *root, *first, *last, *frame, *next, *moved, *vetoed;
	IUIAutomationSelectionPattern* selection;
	IUIAutomationSelectionItemPattern *select_last, *select_vetoed;
	IUIAutomationScrollItemPattern *reveal, *reveal_track;
	RECT bounds;
	POINT origin = {0};
	BOOL multi = TRUE;
	HR(CoInitializeEx(NULL, COINIT_MULTITHREADED));
	HR(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void**)&ui));
	HR(IUIAutomation_ElementFromHandle(ui, window, &host));
	REQUIRE(host && (root = find(ui, host, L"Audit Timeline")));
	HRESULT root_focus = IUIAutomationElement_SetFocus(root);
	CHECK(SUCCEEDED(root_focus) && SendMessageW(window, FOCUS_ONLY, 0, 0), "Win32 UIA root SetFocus is focus-only");
	LRESULT nodes = SendMessageW(window, NODE_COUNT, 0, 0);
	printf("Timeline semantic nodes=%lld, tracks=%d, frame domain=%d\n", (long long)nodes, TRACKS, FRAMES);
	CHECK(nodes == TRACKS + 2, "bounded projection: root + tracks + one frame");
	selection = (IUIAutomationSelectionPattern*)pattern(root, UIA_SelectionPatternId);
	first = find(ui, root, L"Track 0");
	last = find(ui, root, L"Track 11");
	frame = find(ui, root, L"Track 0, frame 71");
	CHECK(selection && first && last, "UIA discovers the track selection model");
	CHECK(frame && focused(frame) && !focused(root) && offscreen(frame), "focus is the offscreen active frame");
	if (!selection || !first || !last || !frame) goto done;

	REQUIRE(SendMessageW(window, BLUR, 0, 0) && !focused(frame));
	HR(IUIAutomationElement_SetFocus(frame));
	CHECK(focused(frame) && SendMessageW(window, FOCUS_ONLY, 0, 0), "frame SetFocus also leaves the model and scroll alone");
	HR(IUIAutomationSelectionPattern_get_CurrentCanSelectMultiple(selection, &multi));
	CHECK(!multi && selected(ui, selection, first), "GetSelection returns only the active track");
	reveal_track = (IUIAutomationScrollItemPattern*)pattern(last, UIA_ScrollItemPatternId);
	REQUIRE(reveal_track);
	int track_before = offscreen(last);
	HRESULT track_reveal = IUIAutomationScrollItemPattern_ScrollIntoView(reveal_track);
	int track_after = offscreen(last);
	LRESULT track_scroll = SendMessageW(window, SCROLL_STATE, 0, 0);
	printf("Track reveal: offscreen %d -> %d, HRESULT=%08lx\n", track_before, track_after, (unsigned long)track_reveal);
	CHECK(track_before && SUCCEEDED(track_reveal) &&
		!track_after && track_scroll == 2 &&
		SendMessageW(window, ACTIVE, 0, START), "track reveal scrolls vertically without changing playhead or selection");
	IUIAutomationScrollItemPattern_Release(reveal_track);
	select_last = (IUIAutomationSelectionItemPattern*)pattern(last, UIA_SelectionItemPatternId);
	REQUIRE(select_last);
	HR(IUIAutomationSelectionItemPattern_Select(select_last));
	CHECK(selected(ui, selection, last) && SendMessageW(window, ACTIVE, TRACKS - 1, START),
		"Select changes only the active track, not the frame range or playhead");
	IUIAutomationElement* container = NULL;
	HR(IUIAutomationSelectionItemPattern_get_CurrentSelectionContainer(select_last, &container));
	CHECK(same(ui, container, root), "the selected track reports TimelineView as its selection container");
	if (container) IUIAutomationElement_Release(container);
	CHECK(retired(frame), "changing active track retires the prior active cell");
	IUIAutomationElement_Release(frame);
	frame = find(ui, last, L"Track 11, frame 71");
	REQUIRE(frame);
	reveal = (IUIAutomationScrollItemPattern*)pattern(frame, UIA_ScrollItemPatternId);
	REQUIRE(reveal);
	int frame_before = offscreen(frame);
	HRESULT frame_reveal = IUIAutomationScrollItemPattern_ScrollIntoView(reveal);
	int frame_after = offscreen(frame);
	LRESULT frame_scroll = SendMessageW(window, SCROLL_STATE, 0, 0);
	printf("Frame reveal: offscreen %d -> %d, HRESULT=%08lx\n", frame_before, frame_after, (unsigned long)frame_reveal);
	CHECK(focused(frame) && frame_before && SUCCEEDED(frame_reveal) && !frame_after && frame_scroll == 3,
		"active frame follows track selection and can reveal on both axes");
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(frame, &bounds));
	CHECK(bounds.right - bounds.left == 10 && bounds.bottom - bounds.top == 20, "revealed frame has exact cell size");
	POINT center = {(bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2};
	IUIAutomationElement* point_element = element_at(ui, center);
	if (point_element) {
		BSTR point_name = NULL;
		CONTROLTYPEID type = 0;
		HR(IUIAutomationElement_get_CurrentName(point_element, &point_name));
		HR(IUIAutomationElement_get_CurrentControlType(point_element, &type));
		printf("Active frame screen point (%ld,%ld): role=%d name='%ls'\n", center.x, center.y,
			(int)type, point_name ? point_name : L"");
		if (point_name) SysFreeString(point_name);
	}
	CHECK(same(ui, frame, point_element), "screen point resolves active frame instead of unnamed viewport");
	if (point_element) IUIAutomationElement_Release(point_element);
	REQUIRE(SendMessageW(window, VIEWPORT_NAME, 1, 0));
	check_point_name(ui, center, L"Named viewport", "an explicitly named implementation child remains discoverable");
	REQUIRE(SendMessageW(window, VIEWPORT_NAME, 0, 0));
	REQUIRE(SendMessageW(window, POINT_BLOCKER, 1, MAKELPARAM(center.x, center.y)));
	check_point_name(ui, center, L"Point blocker", "a later physical branch wins at equal layer and z-index");
	REQUIRE(SendMessageW(window, POINT_BLOCKER, 2, MAKELPARAM(center.x, center.y)));
	point_element = element_at(ui, center);
	CHECK(same(ui, frame, point_element), "a later branch with lower z-index cannot cover the active frame");
	if (point_element) IUIAutomationElement_Release(point_element);
	REQUIRE(SendMessageW(window, POINT_BLOCKER, 3, MAKELPARAM(center.x, center.y)));
	check_point_name(ui, center, L"Point blocker", "a higher layer overrides a lower z-index in that branch");
	REQUIRE(SendMessageW(window, POINT_BLOCKER, 0, 0));
	LRESULT bar_pos = SendMessageW(window, SCROLLBAR_POINT, 0, 0);
	point_element = element_at(ui, (POINT){LOWORD(bar_pos), HIWORD(bar_pos)});
	CONTROLTYPEID bar_type = 0;
	if (point_element) HR(IUIAutomationElement_get_CurrentControlType(point_element, &bar_type));
	CHECK(bar_type == UIA_ScrollBarControlTypeId, "scrollbar remains the target over its painted hit area");
	if (point_element) IUIAutomationElement_Release(point_element);
	REQUIRE(SendMessageW(window, POINT_BUDGET, 1, 0));
	point_element = element_at(ui, center);
	CHECK(same(ui, frame, point_element), "an unrelated clipped provider cannot win the active-frame point");
	if (point_element) IUIAutomationElement_Release(point_element);
	CHECK(SendMessageW(window, POINT_READS, 0, 0) == 0, "fully clipped subtree makes no provider count or node calls");
	POINT owner_point = {175, 185};
	REQUIRE(ClientToScreen(window, &owner_point));
	check_point_name(ui, owner_point, L"Owner's overflow item", "the clip owner's own virtual overflow item can still be hit");
	POINT child_point = {1, 1};
	REQUIRE(ClientToScreen(window, &child_point));
	check_point_name(ui, child_point, L"Clipped child", "a point inside the clip still hits a descendant virtual node");
	REQUIRE(SendMessageW(window, POINT_BUDGET, 0, 0));
	CHECK(SendMessageW(window, WARM, 0, 0) == 0, "32 idempotent playhead writes publish zero revisions");
	REQUIRE(SendMessageW(window, MOVE, 0, 0));
	moved = find(ui, root, L"Track 11");
	next = find(ui, last, L"Track 11, frame 71");
	CHECK(same(ui, last, moved) && same(ui, frame, next) && selected(ui, selection, last),
		"track reorder preserves both retained RuntimeIds and active track");
	if (next) IUIAutomationElement_Release(next);
	if (moved) IUIAutomationElement_Release(moved);

	REQUIRE(SendMessageW(window, SHRINK, 0, 0) && SendMessageW(window, REGROW, 0, 0));
	next = find(ui, last, L"Track 11, frame 71");
	CHECK(retired(frame) && next && !same(ui, frame, next) &&
		IUIAutomationScrollItemPattern_ScrollIntoView(reveal) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE,
		"shrink/regrow never revives the old frame or its action");
	if (next) IUIAutomationElement_Release(next);
	IUIAutomationScrollItemPattern_Release(reveal);
	REQUIRE(SendMessageW(window, CLIP, 0, 0) && ClientToScreen(window, &origin));
	next = find(ui, last, L"Track 11, frame 1");
	REQUIRE(next);
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(next, &bounds));
	printf("Clipped active cell relative to client=(%ld,%ld)-(%ld,%ld)\n",
		bounds.left - origin.x, bounds.top - origin.y, bounds.right - origin.x, bounds.bottom - origin.y);
	CHECK(!offscreen(next) && bounds.left == origin.x + 120 && bounds.top == origin.y + HEIGHT - 8 &&
		bounds.right == origin.x + 130 && bounds.bottom == origin.y + HEIGHT, "active cell is clipped by the host viewport");
	REQUIRE(SendMessageW(window, CLIP_PARENT, 0, 0));
	HR(IUIAutomationElement_get_CurrentBoundingRectangle(next, &bounds));
	CHECK(bounds.bottom == origin.y + HEIGHT - 3, "added ancestor clip shortens the active frame's accessible bounds");
	POINT clip_point = {(bounds.left + bounds.right) / 2, bounds.bottom - 1};
	point_element = element_at(ui, clip_point);
	CHECK(same(ui, next, point_element), "last visible pixel still hits the clipped frame");
	if (point_element) IUIAutomationElement_Release(point_element);
	clip_point.y++;
	point_element = element_at(ui, clip_point);
	CHECK(!same(ui, next, point_element), "first pixel outside the ancestor clip cannot hit the frame");
	if (point_element) IUIAutomationElement_Release(point_element);
	REQUIRE(SendMessageW(window, REMOVE, 0, 0));
	CHECK(retired(last) && retired(next) &&
		IUIAutomationSelectionItemPattern_Select(select_last) == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE,
		"removed track and cell reject retained queries and Select");
	IUIAutomationElement_Release(next);
	IUIAutomationSelectionItemPattern_Release(select_last);
	vetoed = find(ui, root, L"Track 1");
	REQUIRE(vetoed);
	select_vetoed = (IUIAutomationSelectionItemPattern*)pattern(vetoed, UIA_SelectionItemPatternId);
	REQUIRE(select_vetoed && SendMessageW(window, VETO, 1, 0));
	HRESULT refused = IUIAutomationSelectionItemPattern_Select(select_vetoed);
	CHECK(FAILED(refused) && selected(ui, selection, first), "Select honors the pre-change veto");
	REQUIRE(SendMessageW(window, VETO, 0, 0) && SendMessageW(window, REMOVE_ON_SELECT, 0, 0));
	HRESULT removed = IUIAutomationSelectionItemPattern_Select(select_vetoed);
	CHECK(removed == (HRESULT)UIA_E_ELEMENTNOTAVAILABLE && selected(ui, selection, first),
		"Select re-resolves identity after its callback removes the target");
	IUIAutomationSelectionItemPattern_Release(select_vetoed);
	IUIAutomationElement_Release(vetoed);
	REQUIRE(SendMessageW(window, CLEAR, 0, 0));
	next = find(ui, root, L"Replacement");
	CHECK(retired(first) && next && selected(ui, selection, next) && !same(ui, first, next),
		"clear/re-add retires the original track even when the public layer ID is reused");
	if (next) IUIAutomationElement_Release(next);

done:
	if (frame) IUIAutomationElement_Release(frame);
	if (last) IUIAutomationElement_Release(last);
	if (first) IUIAutomationElement_Release(first);
	if (selection) IUIAutomationSelectionPattern_Release(selection);
	IUIAutomationElement_Release(root);
	IUIAutomationElement_Release(host);
	IUIAutomation_Release(ui);
	CoUninitialize();
	printf("TimelineView native UIA: %d/%d assertions passed\n", checks - failures, checks);
	return failures != 0;
}

int main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	if (argc == 3 && !strcmp(argv[1], "--client")) return client((HWND)(UINT_PTR)strtoull(argv[2], NULL, 10));
	REQUIRE(argc == 1);
	wchar_t desktop_name[64], exe[MAX_PATH], command[MAX_PATH + 80];
	HDESK original = GetThreadDesktop(GetCurrentThreadId());
	REQUIRE(swprintf(desktop_name, COUNT(desktop_name), L"XUI-TimelineUIA-%lu", GetCurrentProcessId()) > 0);
	HDESK desktop = CreateDesktopW(desktop_name, NULL, NULL, 0, GENERIC_ALL, NULL);
	REQUIRE(desktop && SetThreadDesktop(desktop));
	HR(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
	WNDCLASSW wc = {.lpfnWndProc = provider_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"XUI.TimelineUIA"};
	REQUIRE(RegisterClassW(&wc));
	HWND window = CreateWindowW(wc.lpszClassName, L"TimelineView native UIA probe", WS_POPUP,
		42, 37, WIDTH, HEIGHT, NULL, NULL, wc.hInstance, NULL);
	REQUIRE(window);
	xui_widget root;
	xui_test_proxy_state_t proxy;
	const xui_context_desc_t ctx = {.iSize = sizeof(ctx), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_timeline_view_desc_t desc = {.iSize = sizeof(desc), .iFrameCount = FRAMES,
		.fLayerHeaderWidth = 100, .fFrameWidth = 10, .fRowHeight = 20, .fRulerHeight = 24};
	xuiTestProxyInit(&proxy);
	OK(xuiCreateEx(&ctx, &context));
	OK(xuiSetProxy(context, &proxy.tProxy));
	OK(xuiSetViewportSize(context, WIDTH, HEIGHT));
	OK(xuiWidgetCreate(context, &root));
	OK(xuiSetRootWidget(context, root));
	OK(xuiWidgetSetLayoutType(root, XUI_LAYOUT_MANUAL));
	OK(xuiWidgetCreate(context, &other));
	OK(xuiWidgetAddChild(root, other));
	OK(xuiWidgetSetFocusable(other, 1));
	OK(xuiWidgetSetRect(other, (xui_rect_t){360, 20, 40, 30}));
	OK(xuiWidgetCreate(context, &clip_parent));
	OK(xuiWidgetAddChild(root, clip_parent));
	OK(xuiWidgetSetLayoutType(clip_parent, XUI_LAYOUT_MANUAL));
	OK(xuiWidgetSetOverflow(clip_parent, XUI_OVERFLOW_HIDDEN));
	OK(xuiWidgetSetRect(clip_parent, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	OK(xuiTimeLineViewCreate(context, &timeline, &desc));
	OK(xuiWidgetAddChild(clip_parent, timeline));
	OK(xuiWidgetSetRect(timeline, (xui_rect_t){20, 20, 320, 108}));
	OK(xuiWidgetSetAccessibleName(timeline, "Audit Timeline"));
	OK(xuiWidgetCreate(context, &blocker_parent));
	OK(xuiWidgetAddChild(root, blocker_parent));
	OK(xuiWidgetSetLayoutType(blocker_parent, XUI_LAYOUT_MANUAL));
	OK(xuiWidgetSetRect(blocker_parent, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	OK(xuiWidgetCreate(context, &blocker));
	OK(xuiWidgetAddChild(blocker_parent, blocker));
	OK(xuiWidgetSetLayer(blocker, XUI_LAYER_NORMAL, 100));
	OK(xuiWidgetSetAccessibleName(blocker, "Point blocker"));
	OK(xuiWidgetSetVisible(blocker_parent, 0));
	xui_widget clipped_child;
	OK(xuiWidgetCreate(context, &point_budget));
	OK(xuiWidgetAddChild(root, point_budget));
	OK(xuiWidgetSetLayoutType(point_budget, XUI_LAYOUT_MANUAL));
	OK(xuiWidgetSetRect(point_budget, (xui_rect_t){0, 0, 25, 25}));
	OK(xuiWidgetSetOverflow(point_budget, XUI_OVERFLOW_HIDDEN));
	OK(xuiWidgetSetAccessibilityProvider(point_budget, probe_count, probe_node, NULL, NULL));
	OK(xuiWidgetCreate(context, &clipped_child));
	OK(xuiWidgetAddChild(point_budget, clipped_child));
	OK(xuiWidgetSetRect(clipped_child, (xui_rect_t){0, 0, 100, 100}));
	OK(xuiWidgetSetAccessibilityProvider(clipped_child, probe_count, probe_node, NULL, &point_reads));
	OK(xuiWidgetSetVisible(point_budget, 0));
	for (int i = 0; i < TRACKS; ++i) {
		char name[32];
		snprintf(name, sizeof(name), "Track %d", i);
		OK(xuiTimeLineViewAddLayer(timeline, name, NULL));
	}
	OK(xuiTimeLineViewSetLayerCallbacks(timeline, changing, NULL, NULL));
	OK(xuiTimeLineViewSelectFrame(timeline, 0, 2, 1));
	OK(xuiTimeLineViewSelectFrame(timeline, 1, 3, 1));
	OK(xuiTimeLineViewSetCurrentFrame(timeline, START));
	OK(xuiSetFocusWidget(context, other));
	selection_base = xuiTimeLineViewGetSelectionChangeCount(timeline);
	frame_base = xuiTimeLineViewGetCurrentFrameChangeCount(timeline);
	OK(xuiInternalNativeAccessibilityBind(context, window, (xui_rect_t){0, 0, WIDTH, HEIGHT}));
	ShowWindow(window, SW_SHOW);
	SetActiveWindow(window);
	SetFocus(window);
	update();
	DWORD length = GetModuleFileNameW(NULL, exe, COUNT(exe));
	REQUIRE(length > 0 && length < COUNT(exe));
	REQUIRE(swprintf(command, COUNT(command), L"\"%ls\" --client %llu", exe, (unsigned long long)(UINT_PTR)window) > 0);
	STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name};
	PROCESS_INFORMATION child;
	REQUIRE(CreateProcessW(exe, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child));
	CloseHandle(child.hThread);
	ULONGLONG start = GetTickCount64();
	DWORD status, wait;
	while ((wait = MsgWaitForMultipleObjects(1, &child.hProcess, FALSE, 50, QS_ALLINPUT)) != WAIT_OBJECT_0) {
		REQUIRE(wait == WAIT_TIMEOUT || wait == WAIT_OBJECT_0 + 1);
		if (GetTickCount64() - start >= 20000) {
			TerminateProcess(child.hProcess, 2);
			REQUIRE(0 && "remote UIA client timed out");
		}
		MSG message;
		while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
	}
	REQUIRE(GetExitCodeProcess(child.hProcess, &status));
	CloseHandle(child.hProcess);
	OK(xuiDestroyChecked(context));
	DestroyWindow(window);
	UnregisterClassW(wc.lpszClassName, wc.hInstance);
	CoUninitialize();
	REQUIRE(SetThreadDesktop(original) && CloseDesktop(desktop));
	return (int)status;
}
