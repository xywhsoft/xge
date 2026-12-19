#include "xge.h"
#include "xui_test_recorder.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>
#include <winnetwk.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

enum { PASS = 0, SETUP_ERROR = 1, FAIL = 2, SKIP = 77, WIDTH = 900, HEIGHT = 620 };

typedef struct {
	WCHAR root[MAX_PATH], child[MAX_PATH], drive[4], device[512];
	int removable;
	DWORD serial;
} fixture_t;

typedef struct {
	int count, code;
	char path[MAX_PATH];
} result_t;

#define OK(e) ((e) == XUI_OK)
#define REQUIRE(e) do { if (!(e)) { fprintf(stderr, "FileDialog line %d: %s\n", __LINE__, #e); goto cleanup; } } while (0)

static int skip(const char* why)
{
	printf("SKIP: %s\n", why);
	return SKIP;
}

static int system_error(const char* operation, DWORD error)
{
	printf("%s: Win32 error %lu\n", operation, (unsigned long)error);
	return 0;
}

static int component(const WCHAR* start, size_t len, int host)
{
	if (!len || start[0] == L'.' || start[len - 1] == L'.') return 0;
	for (size_t i = 0; i < len; ++i) {
		WCHAR c = start[i];
		if (!((c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') ||
			(c >= L'0' && c <= L'9') || c == L'-' || c == L'_' || (host && c == L'.'))) return 0;
	}
	return 1;
}

static int parse_root(fixture_t* f)
{
	const WCHAR* base = f->root;
	if (base[0] == L'\\' && base[1] == L'\\' && !f->removable) {
		const WCHAR* host = base + 2;
		const WCHAR* share = wcschr(host, L'\\');
		if (!share || !component(host, (size_t)(share - host), 1)) return 0;
		base = wcschr(++share, L'\\');
		if (!base || !component(share, (size_t)(base - share), 0)) return 0;
		++base;
	} else {
		WCHAR letter = base[0];
		if (letter >= L'a' && letter <= L'z') letter -= L'a' - L'A';
		if (letter < L'A' || letter > L'Z' || base[1] != L':' || base[2] != L'\\') return 0;
		wcscpy(f->drive, L"A:\\");
		f->root[0] = f->drive[0] = letter;
		base += 3;
	}
	return !wcsncmp(base, L"xui-file-dialog-", 16) && base[16] && component(base, wcslen(base), 0);
}

static DWORD drive_device(WCHAR letter, WCHAR* device, DWORD count)
{
	const WCHAR name[] = {letter, L':', L'\0'};
	return QueryDosDeviceW(name, device, count);
}

static int starts_with(const WCHAR* value, const WCHAR* prefix)
{
	return !_wcsnicmp(value, prefix, wcslen(prefix));
}

static int disk_volume(const WCHAR* device)
{
	const WCHAR prefix[] = L"\\Device\\HarddiskVolume";
	if (!starts_with(device, prefix)) return 0;
	const WCHAR* suffix = device + wcslen(prefix);
	return *suffix && suffix[wcsspn(suffix, L"0123456789")] == L'\0';
}

static int safe_places(const fixture_t* f)
{
	/* Read local mapping metadata only. Never call GetDriveType on ambient drive letters. */
	DWORD drives = GetLogicalDrives();
	if (!drives) return 0;
	for (int i = 0; i < 26; ++i) {
		WCHAR device[512], letter = (WCHAR)(L'A' + i);
		if ((drives & (1u << i)) && letter != f->drive[0] &&
			(!drive_device(letter, device, (DWORD)(sizeof(device) / sizeof(*device))) || !disk_volume(device))) return 0;
	}
	return 1;
}

static int removable_volume(const fixture_t* f, DWORD* serial)
{
	WCHAR device[512], volume[] = L"\\\\.\\A:";
	if (!drive_device(f->drive[0], device, (DWORD)(sizeof(device) / sizeof(*device))) || !disk_volume(device) ||
		GetDriveTypeW(f->drive) != DRIVE_REMOVABLE) return 0;
	volume[4] = f->drive[0];
	HANDLE handle = CreateFileW(volume, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		NULL, OPEN_EXISTING, 0, NULL);
	if (handle == INVALID_HANDLE_VALUE) return system_error("open removable volume metadata", GetLastError());
	STORAGE_PROPERTY_QUERY query = {.PropertyId = StorageDeviceProperty, .QueryType = PropertyStandardQuery};
	union { STORAGE_DEVICE_DESCRIPTOR descriptor; BYTE bytes[4096]; } storage = {0};
	DWORD bytes = 0;
	BOOL ok = DeviceIoControl(handle, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query),
		&storage, sizeof(storage), &bytes, NULL);
	DWORD error = GetLastError();
	CloseHandle(handle);
	if (!ok) return system_error("query removable storage bus", error);
	if (bytes < offsetof(STORAGE_DEVICE_DESCRIPTOR, RawPropertiesLength)) return 0;
	STORAGE_BUS_TYPE bus = storage.descriptor.BusType;
	if (bus != BusTypeUsb && bus != BusTypeSd && bus != BusTypeMmc) return 0;
	if (!GetVolumeInformationW(f->drive, NULL, 0, serial, NULL, NULL, NULL, 0))
		return system_error("query removable volume serial", GetLastError());
	printf("Verified removable storage: drive=%ls bus=%d volume=%08lX\n", f->drive, (int)bus, (unsigned long)*serial);
	return 1;
}

static int verify_root(const fixture_t* f)
{
	HANDLE handle = CreateFileW(f->root, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
	if (handle == INVALID_HANDLE_VALUE) return system_error("open fixture directory metadata", GetLastError());
	BY_HANDLE_FILE_INFORMATION file;
	FILE_REMOTE_PROTOCOL_INFO remote;
	int ok = GetFileInformationByHandle(handle, &file) &&
		(file.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == FILE_ATTRIBUTE_DIRECTORY;
	if (ok && !f->removable) {
		ok = GetFileInformationByHandleEx(handle, FileRemoteProtocolInfo, &remote, sizeof(remote));
		if (!ok) system_error("query fixture remote protocol", GetLastError());
		if (ok) {
			printf("Fixture protocol=0x%lx version=%u.%u flags=0x%lx\n", (unsigned long)remote.Protocol,
				(unsigned)remote.ProtocolMajorVersion, (unsigned)remote.ProtocolMinorVersion, (unsigned long)remote.Flags);
			ok = remote.Protocol == WNNC_NET_LANMAN &&
				!(remote.Flags & (REMOTE_PROTOCOL_INFO_FLAG_LOOPBACK | REMOTE_PROTOCOL_INFO_FLAG_OFFLINE));
		}
	}
	CloseHandle(handle);
	return ok;
}

static int only_entry(const WCHAR* dir, const WCHAR* name, int directory)
{
	WCHAR pattern[MAX_PATH];
	swprintf(pattern, MAX_PATH, L"%ls\\*", dir);
	WIN32_FIND_DATAW data;
	HANDLE find = FindFirstFileW(pattern, &data);
	if (find == INVALID_HANDLE_VALUE) return system_error("enumerate fixture metadata", GetLastError());
	int seen = 0, ok = 0;
	/* At most the expected entry, two dot entries and the end of the list. */
	for (int i = 0; i < 3; ++i) {
		if (wcscmp(data.cFileName, L".") && wcscmp(data.cFileName, L"..")) {
			if (seen || wcscmp(data.cFileName, name) || (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
				!!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != directory ||
				(!directory && (data.nFileSizeHigh || data.nFileSizeLow))) break;
			seen = 1;
		}
		if (!FindNextFileW(find, &data)) {
			ok = seen && GetLastError() == ERROR_NO_MORE_FILES;
			break;
		}
	}
	FindClose(find);
	return ok;
}

static int expected_fixture(const fixture_t* f, const WCHAR* marker)
{
	if (!verify_root(f) || !only_entry(f->root, L"child", 1)) return 0;
	/* Both the server-side rename and a reset between runs may be cached. */
	int attempts = f->removable ? 1 : 13;
	for (int i = 0; i < attempts; ++i) {
		if (i) Sleep(1000);
		if (only_entry(f->child, marker, 0)) return 1;
	}
	return 0;
}

static int observed_removal(const fixture_t* f)
{
	WCHAR device[512];
	if (!drive_device(f->drive[0], device, (DWORD)(sizeof(device) / sizeof(*device))))
		return GetLastError() == ERROR_FILE_NOT_FOUND;
	if (wcscmp(device, f->device) || GetFileAttributesW(f->drive) != INVALID_FILE_ATTRIBUTES) return 0;
	DWORD error = GetLastError();
	printf("Removed-media drive attributes: Win32 error %lu\n", (unsigned long)error);
	return error == ERROR_NOT_READY || error == ERROR_NO_MEDIA_IN_DRIVE || error == ERROR_DEVICE_NOT_CONNECTED;
}

static int checkpoint(const char* instruction)
{
	printf("%s\nPress Enter when done (anything else aborts): ", instruction);
	WCHAR line[8];
	DWORD read;
	return ReadConsoleW(GetStdHandle(STD_INPUT_HANDLE), line, (DWORD)(sizeof(line) / sizeof(*line)), &read, NULL) &&
		((read == 1 && (line[0] == L'\r' || line[0] == L'\n')) || (read == 2 && line[0] == L'\r' && line[1] == L'\n'));
}

static void on_result(xui_file_dialog dialog, int code, const char* path, void* user)
{
	(void)dialog;
	result_t* result = user;
	++result->count;
	result->code = code;
	snprintf(result->path, sizeof(result->path), "%s", path);
}

static int path_is(const char* actual, const char* expected)
{
	return actual && !_stricmp(actual, expected);
}

static int places_match_drive(xui_file_dialog dialog, const fixture_t* f)
{
	/* An empty reader can keep its drive letter even when the media is gone. */
	if (!f->drive[0]) return 1;
	DWORD drives = GetLogicalDrives();
	if (!drives) return system_error("read logical drive mask", GetLastError());
	const char label[] = {(char)f->drive[0], ':', '\\', 0};
	int expected = !!(drives & (1u << (f->drive[0] - L'A')));
	xui_widget places = xuiFileDialogGetRootListWidget(dialog);
	if (!places || xuiTreeViewGetNodeCount(places) <= 0) return 0;
	int matches = 0;
	for (int i = 0; i < xuiTreeViewGetNodeCount(places); ++i) {
		const xui_tree_view_node_t* node = xuiTreeViewGetNode(places, i);
		if (node && path_is(node->sText, label)) ++matches;
	}
	printf("Places %s: expected=%d actual=%d\n", label, expected, matches);
	return matches == expected;
}

static int pending(xui_file_dialog dialog, const result_t* log, const char* path)
{
	return !log->count && xuiFileDialogIsOpen(dialog) && xuiFileDialogGetResult(dialog) == XUI_FILE_DIALOG_RESULT_NONE &&
		path_is(xuiFileDialogGetResultPath(dialog), "") && path_is(xuiFileDialogGetDirectory(dialog), path) &&
		path_is(xuiInputGetText(xuiFileDialogGetPathInputWidget(dialog)), path);
}

static int row_is(xui_file_dialog dialog, const char* name, const char* path, int directory)
{
	return xuiFileDialogGetEntryCount(dialog) == 1 && path_is(xuiFileDialogGetEntryName(dialog, 0), name) &&
		path_is(xuiFileDialogGetEntryPath(dialog, 0), path) && !!xuiFileDialogEntryIsDir(dialog, 0) == directory;
}

static int exercise(const fixture_t* f)
{
	xui_test_recorder_t proxy;
	xui_context context = NULL;
	xui_widget root = NULL;
	xui_file_dialog dialog = NULL;
	result_t log = {0};
	char parent[MAX_PATH], child[MAX_PATH], before[MAX_PATH], after[MAX_PATH], name[MAX_PATH];
	const xge_desc_t engine = {.iRunMode = XGE_RUN_MANUAL};
	const xui_context_desc_t ui = {.iSize = sizeof(ui), .iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED};
	const xui_file_dialog_desc_t desc = {.iSize = sizeof(desc), .sInitialDir = parent, .bModal = 1,
		.sFilter = "Text|*.txt|All|*.*", .onResult = on_result, .pResultUser = &log};
	int engine_ready = 0, status = SETUP_ERROR;
	REQUIRE(WideCharToMultiByte(CP_UTF8, 0, f->root, -1, parent, sizeof(parent), NULL, NULL) &&
		WideCharToMultiByte(CP_UTF8, 0, f->child, -1, child, sizeof(child), NULL, NULL));
	REQUIRE(strlen(child) + sizeof("\\before.txt") <= MAX_PATH);
	strcat(strcpy(before, child), "\\before.txt");
	strcat(strcpy(after, child), "\\after.txt");
	xuiTestRecorderInit(&proxy);
	REQUIRE((engine_ready = xgeInit(&engine) == XGE_OK));
	REQUIRE(OK(xuiCreateEx(&ui, &context)) && OK(xuiTestRecord(context, &proxy.hooks)));
	REQUIRE(OK(xuiSetViewportSize(context, WIDTH, HEIGHT)) && OK(xuiWidgetCreate(context, &root)) &&
		OK(xuiSetRootWidget(context, root)));
	status = FAIL;
	REQUIRE(OK(xuiOpenFileDialog(context, &dialog, &desc)) && OK(xuiLayout(context)));
	REQUIRE(places_match_drive(dialog, f));
	REQUIRE(pending(dialog, &log, parent) && row_is(dialog, "child", child, 1));
	REQUIRE(OK(xuiFileDialogSetDirectory(dialog, child)) && pending(dialog, &log, child) && row_is(dialog, "before.txt", before, 0));
	REQUIRE(OK(xuiFileDialogGoUp(dialog)) && pending(dialog, &log, parent) && row_is(dialog, "child", child, 1));
	REQUIRE(OK(xuiFileDialogSetDirectory(dialog, child)) && pending(dialog, &log, child) && row_is(dialog, "before.txt", before, 0));
	xui_widget list = xuiFileDialogGetFileListWidget(dialog);
	xui_widget input = xuiFileDialogGetNameInputWidget(dialog);
	xui_widget filter = xuiFileDialogGetFilterComboWidget(dialog);
	int selected_filter = xuiComboBoxGetSelected(filter);
	REQUIRE(OK(xuiSetFocusWidget(context, list)) && OK(xuiFileDialogSelectIndex(dialog, 0)) && xuiListViewGetSelected(list) == 0);
	snprintf(name, sizeof(name), "%s", xuiInputGetText(input));
	printf("Enumerated fixture, navigated down/up/down, and selected before.txt: %s\n", child);

	if (f->removable) {
		if (!checkpoint("Safely eject and physically remove only the designated disposable device now.") ||
			!observed_removal(f)) {
			status = skip("operator checkpoint aborted or Windows did not confirm media removal");
			goto cleanup;
		}
		int refresh = xuiFileDialogRefresh(dialog);
		printf("Removed-media refresh: XUI status=%d\n", refresh);
		xrtClearError();
		/* A generic backend error can come from rebuilding Places before
		 * the dialog even tries to stat the missing directory. */
		REQUIRE(refresh == XUI_ERROR_FILE_NOT_FOUND && places_match_drive(dialog, f));
		REQUIRE(pending(dialog, &log, child) && row_is(dialog, "before.txt", before, 0) &&
			xuiListViewGetSelected(list) == 0 && path_is(xuiInputGetText(input), name) &&
			xuiComboBoxGetSelected(filter) == selected_filter && xuiGetFocusWidget(context) == list);
		puts("Confirmed failed refresh preserved the active FileDialog session.");
	}

	const char* change = f->removable ?
		"Reconnect the same device at the same letter, then rename only child\\before.txt to child\\after.txt." :
		"Rename only child\\before.txt to child\\after.txt on the live SMB fixture (preferably from the server side).";
	DWORD serial = 0;
	if (!checkpoint(change) || (f->removable && (!removable_volume(f, &serial) || serial != f->serial)) ||
		!expected_fixture(f, L"after.txt")) {
		status = skip("operator checkpoint aborted, original volume unavailable, or exact changed fixture not visible");
		goto cleanup;
	}
	REQUIRE(pending(dialog, &log, child) && row_is(dialog, "before.txt", before, 0) && xuiListViewGetSelected(list) == 0);
	int refresh = xuiFileDialogRefresh(dialog);
	printf("Changed-fixture refresh: XUI status=%d\n", refresh);
	REQUIRE(OK(refresh) && OK(xuiLayout(context)) && places_match_drive(dialog, f) &&
		pending(dialog, &log, child) && row_is(dialog, "after.txt", after, 0) &&
		xuiListViewGetSelected(list) == -1 && xuiComboBoxGetSelected(filter) == selected_filter);
	REQUIRE(OK(xuiFileDialogSelectIndex(dialog, 0)) && OK(xuiFileDialogCommit(dialog)) && !xuiFileDialogIsOpen(dialog) &&
		log.count == 1 && log.code == XUI_FILE_DIALOG_RESULT_OK && path_is(log.path, after) &&
		xuiFileDialogGetResult(dialog) == log.code && path_is(xuiFileDialogGetResultPath(dialog), after));
	status = PASS;
cleanup:
	if (dialog) xuiFileDialogDestroy(dialog);
	if (context) xuiDestroy(context);
	if (engine_ready) xgeUnit();
	if (status == PASS) printf("PASS: real %s FileDialog acceptance\n", f->removable ? "removable media" : "SMB");
	if (status == FAIL) puts("FAIL: FileDialog acceptance assertion failed");
	if (status == SETUP_ERROR) puts("ERROR: XGE/XUI setup failed");
	return status;
}

int main(void)
{
	fixture_t f = {0};
	WCHAR mode[32], isolated[2];
	DWORD console_mode;
	setvbuf(stdout, NULL, _IONBF, 0);
	DWORD length = GetEnvironmentVariableW(L"XUI_REAL_VOLUME_ROOT", f.root, MAX_PATH);
	if (!length) return skip("no explicit disposable FixtureRoot supplied");
	if (length >= MAX_PATH - 25) return skip("fixture path is too long for the bounded test");
	DWORD mode_length = GetEnvironmentVariableW(L"XUI_REAL_VOLUME_MODE", mode, (DWORD)(sizeof(mode) / sizeof(*mode)));
	if (!mode_length || mode_length >= sizeof(mode) / sizeof(*mode)) return SETUP_ERROR;
	f.removable = !_wcsicmp(mode, L"RemovableCycle");
	if (!f.removable && _wcsicmp(mode, L"SmbChange")) return SETUP_ERROR;
	if (!parse_root(&f)) return skip("FixtureRoot must be an explicit xui-file-dialog-* directory directly under a supported share or drive");
	/* Only this thread: absent media must return errors instead of opening a system dialog. */
	if (!SetThreadErrorMode(SEM_FAILCRITICALERRORS, NULL)) return SETUP_ERROR;
	if (f.drive[0]) {
		if (!drive_device(f.drive[0], f.device, (DWORD)(sizeof(f.device) / sizeof(*f.device)))) {
			system_error("query requested drive mapping", GetLastError());
			return skip("requested fixture drive is unavailable");
		}
		if (f.removable ? !disk_volume(f.device) || GetDriveTypeW(f.drive) != DRIVE_REMOVABLE :
			!starts_with(f.device, L"\\Device\\LanmanRedirector\\") && !starts_with(f.device, L"\\Device\\Mup\\"))
			return skip(f.removable ? "requested drive is not a removable disk volume" : "requested drive is not an SMB mapping");
	}
	if (GetEnvironmentVariableW(L"XUI_REAL_VOLUME_ISOLATED", isolated, 2) != 1 || isolated[0] != L'1')
		return skip("live runs require -IsolatedAccount and the documented fixture/Places preconditions");
	if (!safe_places(&f)) return skip("unmanaged or unrecognized drive mapping present; use the isolated test session");
	if (!GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &console_mode) || !(console_mode & ENABLE_LINE_INPUT))
		return skip("live runs require interactive Windows console input");
	if (f.removable && !removable_volume(&f, &f.serial)) return skip("no verified USB/SD/MMC removable media at the fixture drive");
	swprintf(f.child, MAX_PATH, L"%ls\\child", f.root);
	if (!expected_fixture(&f, L"before.txt"))
		return skip("unverified volume or missing exact initial fixture (only child\\before.txt, empty file, no reparse points)");
	printf("Starting %ls with verified fixture %ls\n", mode, f.root);
	return exercise(&f);
}
