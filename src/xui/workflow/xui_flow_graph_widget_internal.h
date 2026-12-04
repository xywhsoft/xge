#ifndef XUI_FLOW_GRAPH_WIDGET_INTERNAL_H
#define XUI_FLOW_GRAPH_WIDGET_INTERNAL_H

#include "xui.h"

typedef struct xui_flow_graph_widget_state_t {
	uint32_t iRevision, iGeometryRevision;
	int iNodes, iEdges, iSelectedNodes, iSelectedEdges;
	uint64_t iNodeSelectionHash, iEdgeSelectionHash;
	uint64_t iContentGeneration, iItemRemovalRevision;
} xui_flow_graph_widget_state_t;

int xuiInternalFlowGraphGetWidgetState(xui_flow_graph graph, xui_flow_graph_widget_state_t* state);

/* Unlike geometry revision, this changes only when contents are replaced in place. */
int xuiInternalFlowGraphGetContentGeneration(xui_flow_graph graph, uint64_t* generation);

/* Item serials are unique within a contents generation, not across replacements. */
int xuiInternalFlowGraphGetItemEpoch(xui_flow_graph graph, uint64_t* generation, uint64_t* removals);
int xuiInternalFlowGraphGetItemSerial(xui_flow_graph graph, bool edge, int index, uint64_t* serial);
/* Returns the current index, or NOT_FOUND if the key or its lifetime has retired. */
int xuiInternalFlowGraphFindLiveItem(xui_flow_graph graph, bool edge, const char* id, uint64_t serial);

/* Borrowed ID, valid until that selection entry is removed. Selection order is unstable. */
int xuiInternalFlowGraphGetSelectedId(xui_flow_graph graph, bool edge, int index, const char** id);

/* Only the actual native composite may rebind its owned canvas part. */
int xuiInternalFlowGraphWidgetSetGraph(xui_widget widget,xui_flow_graph graph,
    int ownGraph,xui_widget authority);
/* A late invalidate/cleanup error does not undo the borrowed slot publication. */
int xuiInternalFlowGraphWidgetSetGraphPublished(xui_widget widget,xui_flow_graph graph,
    int ownGraph,xui_widget authority,bool* published);
/* Destruction preparation only: stop a composite part borrowing its model
 * before the owning composite performs checked model release. */
int xuiInternalFlowGraphWidgetPrepareModelRelease(xui_widget widget,xui_widget authority);

#endif
