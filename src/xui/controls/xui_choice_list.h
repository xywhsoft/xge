#ifndef XUI_CHOICE_LIST_H
#define XUI_CHOICE_LIST_H

#include "xui_choice.h"

typedef struct choice_entry {
	char* text;
	int id;
	bool disabled, selected, marked;
} choice_entry;

typedef struct choice_index {
	int id, index;
} choice_index;

typedef struct choice_model {
	choice_entry* items;
	choice_index* ids;
	int count, selected;
} choice_model;

typedef struct choice_list {
	choice_base* base;
	choice_model* model;
	xui_widget view, input;
	int side; /* -1 for MultiSelect, 0/1 for Transfer */
	char* filter;
	int *map, *flags;
	int count;
	bool hasEnabled;
	void (*checked)(struct choice_list*, int index);
} choice_list;

int xuiInternalListViewReadChecks(xui_widget view, int* flags, int count, int index);
int xuiInternalListViewApplyChecks(xui_widget view, const int* flags, int count, int row);
void choiceFree(choice_model* m);
int choiceBuild(choice_model* out, const xui_choice_item_t* items, int count, int limit);
choice_entry* choiceFind(choice_model* model, int id);
int choiceCopy(const choice_model* model, int* ids, int capacity);
int choiceListInit(choice_list* list, choice_base* b, choice_model* model, int side,
	void (*checked)(choice_list*, int), xui_list_view_activate_proc activate);
int choiceListRebuild(choice_list* list);
int choiceListChecks(choice_list* list, int row);
int choiceListCheckEntry(choice_list* list, const choice_entry* entry);
int choiceListFilter(choice_list* list, const char* text);
void choiceListDispose(choice_list* list);
#endif
