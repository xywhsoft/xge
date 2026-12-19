#include "xui_control_fixture.h"

static int saved, changed;

static int save(xui_widget widget, const xui_event_t* event, void* user)
{
	(void)widget; (void)event; (void)user;
	++saved;
	return XUI_EVENT_DISPATCH_STOP;
}

static int validate(xui_widget widget, xui_hotkey_value_t old, xui_hotkey_value_t next,
	char* reason, size_t capacity, void* user)
{
	(void)user;
	CHECK(old.iKey == xuiHotKeyInputGetValue(widget).iKey);
	if (next.iKey == 'X') {
		OK(xuiHotKeyInputSetValue(widget, (xui_hotkey_value_t){'Y', 0}));
		return 1;
	}
	if (next.iKey == 'S' && next.iModifiers == XUI_MOD_CTRL) {
		snprintf(reason, capacity, "Save");
		return 0;
	}
	return 1;
}

static void change(xui_widget widget, xui_hotkey_value_t value, void* user)
{
	(void)user;
	CHECK(xuiHotKeyInputGetValue(widget).iKey == value.iKey);
	++changed;
	if (value.iKey == 'Q') xuiWidgetDestroy(widget);
}

static void press(int key, uint32_t mods)
{
	uint32_t result;
	OK(xuiInputKeyDownEx(ui, key, mods, &result));
	CHECK(result & XUI_INPUT_RESULT_CONSUMED);
	OK(xuiInputKeyUpEx(ui, key, mods, &result));
	CHECK(result & XUI_INPUT_RESULT_CONSUMED);
}

int main(void)
{
	start();
	xui_hotkey_input_desc_t desc = {.tValue = {'P', XUI_MOD_SHIFT | XUI_MOD_CTRL}};
	OK(xuiHotKeyInputCreate(ui, &w, &desc));
	attach(0, 0, 230, 32);
	OK(xuiHotKeyRegister(ui, root, 'S', XUI_MOD_CTRL, save, NULL));
	OK(xuiHotKeyInputSetValidator(w, validate, NULL));
	OK(xuiHotKeyInputSetOnChanged(w, change, NULL));
	OK(xuiHotKeyInputSetRadius(w, 5));
	CHECK(!strcmp(xuiHotKeyInputGetDisplayText(w), "Ctrl + Shift + P"));
	CHECK(xuiHotKeyInputSetValue(w, (xui_hotkey_value_t){0, XUI_MOD_CTRL}) == XUI_ERROR_INVALID_ARGUMENT);
	draw(0);
	OK(xuiInputPointerDown(ui, 10, 10, 1, 1));
	OK(xuiInputPointerUp(ui, 10, 10, 1, 0));
	OK(xuiDispatchPendingEvents(ui));
	CHECK(xuiHotKeyInputIsCapturing(w));
	OK(xuiInputSetModifiers(ui, XUI_MOD_CTRL));
	OK(xuiUpdate(ui, 0));
	CHECK(!strcmp(xuiHotKeyInputGetDisplayText(w), "Ctrl"));
	press('S', XUI_MOD_CTRL);
	CHECK(!saved && !changed && xuiHotKeyInputIsCapturing(w));
	CHECK(!strcmp(xuiHotKeyInputGetError(w), "Save") && xuiHotKeyInputGetValue(w).iKey == 'P');
	draw(0);
	CHECK(pixels[0][75][0] > pixels[0][75][1]);
	press(XUI_KEY_ESCAPE, 0);
	CHECK(!xuiHotKeyInputIsCapturing(w) && !xuiHotKeyInputGetError(w));
	OK(xuiInputKeyDown(ui, 'S', XUI_MOD_CTRL));
	OK(xuiInputKeyUp(ui, 'S', XUI_MOD_CTRL));
	CHECK(saved == 1);
	press(XUI_KEY_ENTER, 0);
	press(XUI_KEY_F2, 0);
	CHECK(changed == 1 && xuiHotKeyInputGetValue(w).iKey == XUI_KEY_F2);
	OK(xuiHotKeyInputBeginCapture(w));
	press('X', 0);
	CHECK(changed == 1 && xuiHotKeyInputGetValue(w).iKey == 'Y');
	OK(xuiHotKeyInputBeginCapture(w));
	OK(xuiInputKeyDown(ui, XUI_KEY_TAB, 0));
	CHECK(!xuiHotKeyInputIsCapturing(w));
	OK(xuiHotKeyInputBeginCapture(w));
	OK(xuiSetFocusWidget(ui, NULL));
	OK(xuiDispatchPendingEvents(ui));
	CHECK(!xuiHotKeyInputIsCapturing(w));
	OK(xuiHotKeyInputBeginCapture(w));
	press(XUI_KEY_BACKSPACE, 0);
	CHECK(!xuiHotKeyInputGetValue(w).iKey && changed == 2);
	OK(xuiHotKeyInputSetReadOnly(w, 1));
	CHECK(xuiHotKeyInputBeginCapture(w) == XUI_ERROR_INVALID_STATE);
	OK(xuiHotKeyInputSetReadOnly(w, 0));
	OK(xuiHotKeyInputSetValidator(w, NULL, NULL));
	OK(xuiHotKeyInputBeginCapture(w));
	OK(xuiInputKeyDown(ui, 'S', XUI_MOD_CTRL));
	OK(xuiInputKeyDown(ui, 'S', XUI_MOD_CTRL));
	OK(xuiInputKeyUp(ui, 'S', XUI_MOD_CTRL));
	CHECK(saved == 1 && changed == 3);
	OK(xuiHotKeyInputBeginCapture(w));
	OK(xuiInputKeyDown(ui, 'Q', 0));
	CHECK(changed == 4);
	finish();
	puts("HotKeyInput passed");
	return 0;
}
